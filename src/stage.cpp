#include "stage.hpp"
#include "launch.hpp"
#include "frame.hpp"
#include "gpu.hpp"
#include "prism.hpp"
#include "result_graph.hpp"
#include "selection.hpp"
#include "sprite.hpp"
#include "video.hpp"
#include <algorithm>
#include <cairo-xcb.h>
#include <limits>
#include <numbers>
#include <random>
#include <set>

namespace play {
namespace {
using Surface =
    std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)>;
using Context = std::unique_ptr<cairo_t, decltype(&cairo_destroy)>;
namespace fs = std::filesystem;

struct Canvas {
    std::unique_ptr<xcb_connection_t, decltype(&xcb_disconnect)> connection{
        nullptr, xcb_disconnect};
    Surface output{nullptr, cairo_surface_destroy};
    Surface buffer;
    Context ctx{cairo_create(buffer.get()), cairo_destroy};
    cairo_t *c = ctx.get();
    bool dirty{};

    Canvas(uint32_t window, SDL_Point size, bool overlay)
        : buffer(cairo_image_surface_create(overlay ? CAIRO_FORMAT_ARGB32
                                                    : CAIRO_FORMAT_RGB24,
                                            size.x, size.y),
                 cairo_surface_destroy) {
        if (cairo_status(c))
            throw std::runtime_error("cannot create frame buffer");
        cairo_scale(c, size.x / 1920., size.y / 1080.);
        if (!window)
            return;
        connection.reset(xcb_connect(nullptr, nullptr));
        auto x = connection.get();
        if (!x || xcb_connection_has_error(x))
            throw std::runtime_error("X11 unavailable");
        std::unique_ptr<xcb_get_window_attributes_reply_t, decltype(&free)>
            attr(xcb_get_window_attributes_reply(
                     x, xcb_get_window_attributes(x, window), nullptr),
                 free);
        if (!attr)
            throw std::runtime_error("window unavailable");
        for (auto s = xcb_setup_roots_iterator(xcb_get_setup(x)); s.rem;
             xcb_screen_next(&s))
            for (auto d = xcb_screen_allowed_depths_iterator(s.data); d.rem;
                 xcb_depth_next(&d))
                for (auto v = xcb_depth_visuals_iterator(d.data); v.rem;
                     xcb_visualtype_next(&v))
                    if (v.data->visual_id == attr->visual) {
                        output.reset(cairo_xcb_surface_create(x, window, v.data,
                                                              size.x, size.y));

                        return;
                    }
        throw std::runtime_error("missing X11 visual");
    }

    ~Canvas() {
        // Finish Cairo's cached device before closing this stage's XCB connection.
        if (output)
            if (auto *device = cairo_surface_get_device(output.get()))
                cairo_device_finish(device);
    }

    void present(SDL_Point pixels, SDL_Rect view, SDL_Point size) {
        cairo_xcb_surface_set_size(output.get(), pixels.x, pixels.y);
        Context dst(cairo_create(output.get()), cairo_destroy);
        cairo_set_source_rgb(dst.get(), 0, 0, 0);
        cairo_paint(dst.get());
        cairo_translate(dst.get(), view.x, view.y);
        cairo_scale(dst.get(), double(view.w) / size.x,
                    double(view.h) / size.y);
        cairo_set_source_surface(dst.get(), buffer.get(), 0, 0);
        cairo_paint(dst.get());
        cairo_surface_flush(output.get());
        if (cairo_status(c) || cairo_status(dst.get()) ||
            xcb_flush(connection.get()) <= 0)
            throw std::runtime_error("display failed");
    }

    void box(double x, double y, double w, double h, unsigned color,
             double alpha = 1) {
        dirty = true;
        cairo_set_source_rgba(c, (color >> 16) / 255.,
                              ((color >> 8) & 255) / 255., (color & 255) / 255.,
                              alpha);
        cairo_rectangle(c, x, y, w, h);
        cairo_fill(c);
    }

    void label(int x, int y, int size, const std::string &text,
               unsigned color = 0xffffff) {
        dirty = true;
        cairo_set_font_size(c, size);
        cairo_move_to(c, x, y);
        cairo_set_source_rgb(c, (color >> 16) / 255.,
                             ((color >> 8) & 255) / 255., (color & 255) / 255.);
        cairo_show_text(c, text.c_str());
    }

    void paint(cairo_surface_t *src, const Element &e) {
        double w = e.sw > 0 ? e.sw : cairo_image_surface_get_width(src);
        double h = e.sh > 0 ? e.sh : cairo_image_surface_get_height(src);
        if (w <= 0 || h <= 0 || e.w <= 0 || e.h <= 0)
            return;
        cairo_save(c);
        if (e.clip.w > 0 && e.clip.h > 0) {
            cairo_rectangle(c, e.clip.x, 1080 - e.clip.y - e.clip.h, e.clip.w,
                            e.clip.h);
            cairo_clip(c);
        }
        cairo_translate(c, e.x, 1080 - e.y - e.h);
        if (e.angle) {
            auto pivot = e.pivot();
            cairo_translate(c, pivot.x * e.w, pivot.y * e.h);
            cairo_rotate(c, -e.angle * std::numbers::pi / 180);
            cairo_translate(c, -pivot.x * e.w, -pivot.y * e.h);
        }
        cairo_scale(c, e.w / w, e.h / h);
        cairo_rectangle(c, 0, 0, w, h);
        cairo_clip(c);
        cairo_set_source_surface(c, src, -e.sx, -e.sy);
        auto filter = e.filter ? CAIRO_FILTER_BILINEAR : CAIRO_FILTER_NEAREST;
        cairo_pattern_set_filter(cairo_get_source(c), filter);
        if (e.blend == 2)
            cairo_set_operator(c, CAIRO_OPERATOR_ADD);
        if (e.blend == 4)
            cairo_set_operator(c, CAIRO_OPERATOR_MULTIPLY);
        cairo_paint_with_alpha(c, e.tint.a / 255.);
        cairo_restore(c);
    }

    void picture(const Image &image, const Element &e) {
        if (!image)
            return;
        Surface src(cairo_image_surface_create_for_data(
                        reinterpret_cast<unsigned char *>(image->data.data()),
                        CAIRO_FORMAT_ARGB32, image->width, image->height,
                        image->width * 4),
                    cairo_surface_destroy);
        paint(src.get(), e);
    }
};

std::string number(int v) { return std::to_string(v); }

void amounts(Canvas &canvas, const Selection &skin, const settings::LaneView &v,
             int duration) {
    // Top of the graph column in the seven-key layout.
    constexpr int x = 550, y = 120, w = 270, h = 120;
    for (const auto &e : skin.items()) {
        if (!e.id.starts_with("@lane:lane") && !e.id.starts_with("gauge") &&
            e.id != "bga")
            continue;
        if (e.x < x + w && e.x + e.w > x && e.y < 1080 - y &&
            e.y + e.h > 1080 - y - h)
            return;
    }
    canvas.box(x, y, w, h, prism::panel);
    auto row = [&](int index, const char *name, std::string value,
                   unsigned color) {
        int baseline = y + 32 + index * 35;
        canvas.label(x + 12, baseline, 22, name, color);
        canvas.label(x + 106, baseline, 22, value, color);
    };
    row(0, "Cover",
        v.sudden ? number(v.effectiveCover()) : number(v.cover) + " Off",
        prism::text);
    row(1, "Lift",
        v.lifted ? number(v.effectiveLift()) : number(v.lift) + " Off",
        prism::text);
    row(2, "Green", number(int64_t(duration) * 3 / 5), prism::spectrum.front());
}
} // namespace

int Stage::replayButton(float x, float y) {
    std::lock_guard lock(mutex);
    for (auto it = buttons.rbegin(); it != buttons.rend(); ++it) {
        auto r = it->rect;
        if (x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h)
            return replay::button(it->action);
    }
    return -1;
}

void Stage::draw(std::stop_token stop, uint32_t id, const fs::path &root,
                 const fs::path &dir, const Timeline &t, bms::Mapping mapping,
                 size_t warnings, Sink sink, SDL_Point size, int milliHz,
                 bool gpuCapture) {
    try {
        if (size.x <= 0 || size.y <= 0 || size.x > 8192 || size.y > 8192)
            throw std::invalid_argument("invalid capture size");

        Snapshot start;
        {
            std::lock_guard lock(mutex);
            start = state;
        }
        auto initial = start.screen;
        const auto presentationOptions = start.options.display;
        auto original = size;
        if (!sink) {
            auto view = presentation::fit(size.x, size.y);
            size = {view.w, view.h};
        }
        std::map<std::string, Element> items;
        int scene = initial == Screen::Game     ? 2
                    : initial == Screen::Decide ? 1
                    : start.course              ? 4
                                                : 3;
        SelectionStart options{.deferFirstSample = initial == Screen::Game,
                               .decorationSeed =
                                   sink && initial != Screen::Decide
                                       ? std::optional<uint32_t>(42)
                                       : std::nullopt};
        if (!sink && initial == Screen::Result && start.unsaved)
            options.decorationSeed = std::random_device{}();
        auto load = [&](ResultScores scores) {
            scores.breaks = start.skin.counts[3] + start.skin.counts[4];
            auto skin = configured
                            ? configured->load(scene, {}, scores, options)
                            : std::make_unique<Selection>(
                                  root / launch::stages[scene - 1], fs::path{},
                                  scores, options);
            skin->target = start.target;
            skin->record.details = decided;
            if (sink)
                skin->trace.emplace();
            return skin;
        };
        auto loaded = load(start.scores);
        timing = loaded->timing;
        std::map<std::string, skin::Sheet> sheets;
        std::unique_ptr<skin::Gpu> gpu;
        auto loadSheet = [&](const std::string &path) -> skin::Sheet & {
            auto [it, added] = sheets.try_emplace(path, path);
            if (added && gpu)
                gpu->retain(it->second);
            return it->second;
        };
        if (initial == Screen::Game && (!sink || gpuCapture)) {
            try {
                gpu = std::make_unique<skin::Gpu>(sink ? 0 : id, size.x, size.y,
                                                  presentationOptions.sync);
                // Preload declared sources before the session starts its song clock.
                for (const auto &path : loaded->gameSheets()) {
                    if (stop.stop_requested())
                        return;
                    loadSheet(path);
                }
            } catch (const std::exception &error) {
                gpu.reset();
                if (sink)
                    throw;
                std::fprintf(stderr, "GPU unavailable, using software: %s\n",
                             error.what());
            }
        }
        Canvas canvas(sink || gpu ? 0 : id, size, bool(gpu));
        auto overlay = [&] {
            if (!gpu || !canvas.dirty)
                return;
            cairo_surface_flush(canvas.buffer.get());
            Element full{};
            full.w = 1920;
            full.h = 1080;
            gpu->picture(reinterpret_cast<uint32_t *>(
                             cairo_image_surface_get_data(canvas.buffer.get())),
                         size.x, size.y, full, 3);
            cairo_save(canvas.c);
            cairo_set_operator(canvas.c, CAIRO_OPERATOR_CLEAR);
            cairo_paint(canvas.c);
            cairo_restore(canvas.c);
            canvas.dirty = false;
        };

        std::set<std::string> missing;
        skin::Target target{
            reinterpret_cast<uint32_t *>(
                cairo_image_surface_get_data(canvas.buffer.get())),
            size.x,
            size.y,
            cairo_image_surface_get_stride(canvas.buffer.get()) / 4,
            size.x / 1920.,
            size.y / 1080.,
            true,
            gpu.get()};
        ResultGraphs plots;
        TextRenderer text;
        std::vector<Button> targets;
        Video tracks[3];
        std::weak_ptr<Pixels> uploaded[3];
        int laneBpm = 0, laneDuration = 0;
        auto passed = t.notes.begin();
        std::array<const scoring::Note *, 8> holds{};
        using Clock = std::chrono::steady_clock;
        bool comparisonUnavailable = false;
        SwapGuard swaps;
        const auto epoch = Clock::now();
        while (!stop.stop_requested()) {
            const auto started = Clock::now();
            Snapshot s;
            {
                std::lock_guard lock(mutex);
                s = state;
            }
            // Some Result skins choose destinations from prior scores at load.
            if (initial == Screen::Result && start.unsaved && !s.unsaved) {
                try {
                    loaded = load(s.scores);
                } catch (const std::exception &error) {
                    comparisonUnavailable = true;
                    std::fprintf(stderr,
                                 "Cannot refresh Result comparisons: %s\n",
                                 error.what());
                }
                start.unsaved = false;
            }
            auto &skin = *loaded;
            auto pixels = output.load();
            if (pixels.x <= 0 || pixels.y <= 0)
                pixels = original;
            auto area = presentation::fit(pixels.x, pixels.y);
            if (gpu) {
                if (!sink)
                    gpu->viewport(area.x, pixels.y - area.y - area.h, area.w,
                                  area.h);
                gpu->begin();
            } else
                canvas.box(0, 0, 1920, 1080, 0);
            int ex = s.courseNotes ? s.scores.ex : s.last ? s.last->ex : 0;
            if (s.displayedGraph)
                s.graph = *s.displayedGraph;
            int active = initial == Screen::Result ? s.graph
                         : s.gaugeTick             ? int(s.gaugeTick->active)
                         : s.last                  ? int(s.last->active)
                                                   : s.options.view.gauge;
            int gauge = s.gaugeTick  ? int(s.gaugeTick->levels[active])
                        : s.last     ? int(s.last->levels[active])
                        : s.course   ? int(s.initial)
                        : active < 3 ? 20
                                     : 100;
            auto frame = s.skin;
            frame.ex = ex;
            frame.clear = s.lamp != scoring::Lamp::Failed;
            frame.scratch = (s.held & 128) != 0;
            frame.combo = s.last ? s.last->combo : 0;
            frame.gauge = s.gaugeTick ? s.gaugeTick->levels[active]
                          : s.last    ? s.last->levels[active]
                          : s.course  ? s.initial
                                      : gauge;
            frame.gaugeType = s.courseGauge ? s.courseGauge : active;
            frame.notes = s.courseNotes ? s.courseNotes : t.judgments;
            const auto &view = s.options.view;
            frame.lamp = skinLamp(s.lamp);
            frame.bestLamp = s.scores.bestLamp;
            if (s.mode < 4)
                for (int i = 0; i < 7; ++i)
                    frame.layout[mapping[i]] = i + 1;
            frame.unsaved = s.unsaved || comparisonUnavailable;
            frame.adjusting = s.adjusting;
            // Skin properties are sampled before the lane renderer advances.
            frame.bpm = laneBpm;
            auto elapsed =
                !frame.playing() ? 0 : std::max<int64_t>(0, s.now + 500000);
            frame.progress =
                std::clamp(double(elapsed) / (t.finish + 500000), 0., 1.);
            frame.remaining =
                std::max<int64_t>(0, t.finish + 500000 - elapsed + 1000000) /
                1000000;
            const auto &v = view;
            double cover = v.effectiveCover() / 1000.;
            float speed = s.manualSpeed ? s.manualSpeed : t.hispeed(v);
            frame.speed = int(std::min<double>(
                speed * 100.f, std::numeric_limits<int>::max()));
            if (initial == Screen::Game) {
                frame.laneDuration = laneDuration;
                auto scene = [&](int64_t song) {
                    return (t.autoplay || s.skin.playback) ? song
                                                           : s.sceneTime(song);
                };
                if (s.last) {
                    frame.grade = int(s.last->grade);
                    frame.fast = s.last->offset >= 0;
                }
                for (int i = 0; i < 8; ++i) {
                    if (auto time = s.skin.bombs[i])
                        frame.bombs[mapping[i]] = time;
                    else
                        frame.bombs[mapping[i]] = 0;
                    if (frame.presses[i])
                        frame.presses[i] = scene(frame.presses[i] - 1) + 1;
                    if (frame.holds[i])
                        frame.holds[i] = scene(frame.holds[i] - 1) + 1;
                    if (frame.releases[i])
                        frame.releases[i] = scene(frame.releases[i] - 1) + 1;
                }
            }
            skin.rival = s.rival;
            skin.sample(frame, 0, view, !s.hidden);
            if (!ready)
                timing = skin.timing;
            items.clear();
            cairo_surface_flush(canvas.buffer.get());
            for (const auto &e : skin.items())
                if (e.id.starts_with("@lane:"))
                    items[e.id.substr(6)] = e;
            auto drawBga = [&](const Element &screen) {
                auto cues = t.at(s.now, s.miss);
                Image images[3];
                for (int i = 0; i < 3; i++)
                    images[i] =
                        tracks[i].sample(cues[i], s.now, t, dir, i == 1);
                static const skin::Sheet black(0xff000000u);
                if (gpu)
                    gpu->retain(black);
                target.draw(black, screen);
                cairo_surface_mark_dirty(canvas.buffer.get());
                auto picture = [&](int i) {
                    if (!images[i])
                        return;
                    if (gpu) {
                        const auto &frame = images[i];
                        bool cached = uploaded[i].lock() == frame;
                        gpu->picture(cached ? nullptr : frame->data.data(),
                                     frame->width, frame->height, screen, i);
                        uploaded[i] = frame;
                    } else
                        canvas.picture(images[i], screen);
                };
                if (!s.hidden) {
                    if (images[2])
                        picture(2);
                    else
                        for (int i = 0; i < 2; i++)
                            picture(i);
                }
            };
            auto display = std::max<int64_t>(0, s.now) + v.offset * 1000;
            auto drawNotes = [&] {
                double lift = v.effectiveLift() / 1000.;
                laneBpm =
                    int(std::clamp(t.segment(display).running, 0., 1000000.));
                laneDuration = t.durationAt(display, speed, cover);
                double start = t.distance(display);
                auto offset = [&](int64_t us) {
                    return (t.distance(us) - start) * speed;
                };
                for (int i = 0; i < 8; i++) {
                    auto &lane = items.at("lane" + number(i + 1));
                    auto line = 1080 - lane.y - lane.h * lift;
                    if (v.assist & 4) {
                        for (int ms : {220, 150, 60, 20}) {
                            auto d = offset(display + (ms + (i == 7 ? 10 : 0)) *
                                                          10 * t.rules.rank);
                            double h =
                                lane.h * (1 - lift) * std::min(d, 1 - cover);
                            canvas.box(lane.x, line - h, lane.w - 2, h,
                                       ms == 20    ? 0x50ccff
                                       : ms == 60  ? 0xffff33
                                       : ms == 150 ? 0xff9933
                                                   : 0xff3333,
                                       .35);
                        }
                    }
                }
                if (v.assist & 32) {
                    for (auto it = std::ranges::upper_bound(
                             t.scroll, display, {}, &Timeline::Segment::time);
                         it != t.scroll.end() && offset(it->time) < 1 - cover;
                         ++it) {
                        auto &lane = items.at("lane1");
                        canvas.label(
                            lane.x,
                            1080 - lane.y -
                                lane.h * (lift + (1 - lift) * offset(it->time)),
                            18,
                            it->bpm ? std::format("{:.1f}", it->bpm) : "STOP");
                    }
                }
                cairo_surface_flush(canvas.buffer.get());
                overlay();
                auto first = std::ranges::lower_bound(t.notes, display, {},
                                                      &scoring::Note::start);
                // Include holds whose heads have passed the line.
                auto note = [&](const scoring::Note &n, bool mine = false) {
                    auto i = mapping[n.lane];
                    auto &lane = items.at("lane" + number(i + 1));
                    auto y = [&](int64_t time) {
                        return lane.y +
                               lane.h *
                                   (lift + (1 - lift) * std::clamp(offset(time),
                                                                   0., 1.));
                    };
                    SDL_FRect clip{lane.x, float(lane.y + lane.h * lift),
                                   lane.w, float(lane.h * (1 - lift))};
                    auto tile = [&](std::string kind, double pos,
                                    double height = 0) {
                        auto it = items.find(kind + number(i + 1));
                        if (it == items.end() || it->second.path.empty())
                            return false;
                        auto e = it->second;
                        e.y = pos;
                        if (height > 0)
                            e.h = height;
                        e.clip = clip;
                        auto &sheet = loadSheet(e.path);
                        if (sheet.pixels.empty()) {
                            if (missing.insert(e.path).second)
                                std::fprintf(stderr,
                                             "Missing lane sheet for %s\n",
                                             e.id.c_str());
                            return false;
                        }
                        target.draw(sheet, e);
                        return true;
                    };
                    auto bottom = y(n.start);
                    if (mine) {
                        if (!tile("mine", bottom)) {
                            // Keep damaging objects visible even on skins without mine art.
                            static const skin::Sheet warning(0xffff3030u);
                            Element marker{};
                            marker.x = lane.x;
                            marker.y = bottom;
                            marker.w = lane.w;
                            marker.h = 18;
                            marker.sw = marker.sh = 1;
                            marker.clip = clip;
                            target.draw(warning, marker);
                        }
                        return;
                    }
                    if ((v.assist & 16) && s.last &&
                        s.last->note == size_t(&n - t.notes.data()) &&
                        items.contains("processed" + number(i + 1))) {
                        tile("processed", bottom);
                        return;
                    }
                    if (n.end) {
                        auto top = y(*n.end);
                        auto index = size_t(&n - t.notes.data());
                        bool active = s.activeHold(i, index);
                        auto available = [&](std::string kind) {
                            return items.contains(kind + number(i + 1));
                        };
                        bool hell =
                            n.type == bms::Hold::HCN && available("hcnbody");
                        std::string body = active && available("lnactive")
                                               ? "lnactive"
                                               : "lnbody";
                        if (hell) {
                            bool modern = available("hcnbodyActive");
                            body = modern
                                       ? (active ? "hcnbodyActive" : "hcnbody")
                                       : (active ? "hcnbody" : "hcnactive");
                            if (!active && s.passing[i] == index)
                                body = modern
                                           ? (s.gaining[i] ? "hcnbodyReactive"
                                                           : "hcnbodyMiss")
                                           : (s.gaining[i] ? "hcndamage"
                                                           : "hcnreactive");
                            if (!available(body))
                                body = "hcnbody";
                        } else if (n.type == bms::Hold::CN) {
                            if (available("lnbodyActive"))
                                body = active ? "lnbodyActive" : "lnbody";
                            else
                                body = !active && available("lnactive")
                                           ? "lnactive"
                                           : "lnbody";
                        }
                        if (top > bottom)
                            tile(body, bottom, top - bottom);
                        tile(hell ? "hcnend" : "lnend", top);
                        tile(hell ? "hcnstart" : "lnstart", bottom);
                    } else
                        tile("note", bottom);
                };
                for (auto it = std::ranges::lower_bound(t.mines, display, {},
                                                        &bms::LaneEvent::time);
                     it != t.mines.end() && offset(it->time) <= 1; ++it)
                    note({it->lane, it->time}, true);
                if (passed > first) {
                    passed = t.notes.begin();
                    holds = {};
                }
                while (passed != first) {
                    if (passed->end)
                        holds[passed->lane] = &*passed;
                    ++passed;
                }
                for (auto n : holds)
                    if (n && *n->end >= display)
                        note(*n);
                for (auto it = first;
                     it != t.notes.end() && offset(it->start) <= 1; ++it)
                    note(*it);
            };
            for (auto &e : skin.items()) {
                if (e.id.starts_with("@lane:"))
                    continue;
                if (e.id == "@notes" && initial == Screen::Game) {
                    cairo_surface_mark_dirty(canvas.buffer.get());
                    drawNotes();
                    if (!laneActive)
                        laneActive = true;
                    cairo_surface_mark_dirty(canvas.buffer.get());
                    continue;
                }
                if (e.id == "bga" && initial == Screen::Game) {
                    cairo_surface_mark_dirty(canvas.buffer.get());
                    drawBga(e);
                    cairo_surface_flush(canvas.buffer.get());
                    continue;
                }
                if (e.id == "@timing" || e.id == "@distribution") {
                    if (s.judgments)
                        plots.draw(target, e, t, s);
                    continue;
                }
                if (e.id == "@gaugegraph") {
                    plots.gauge(target, e, s);
                    continue;
                }
                {
                    if (e.id == "-110") {
                        static const skin::Sheet black(0xff000000u);
                        target.draw(black, e);
                    }
                    if (e.id == "-100" && decided && decided->stage)
                        target.draw(*decided->stage, e);
                    if (!e.text.empty()) {
                        auto style = e.style;
                        if (initial != Screen::Decide && e.vertex)
                            style.color = *e.vertex;
                        if (!style.box.w && !style.overflow)
                            style.box.w = 1920;

                        if (!style.box.h) {
                            style.box.h = style.size;
                            style.box.y -= style.size;
                        }
                        text.draw(e.text, style, target, e.clip);
                    }
                }
                const auto &path = e.path;
                if (path.empty())
                    continue;
                auto &sheet = loadSheet(path);
                if (sheet.pixels.empty()) {
                    if (e.id != "bg") {
                        if (missing.insert(path).second)
                            std::fprintf(stderr, "Missing skin sheet for %s\n",
                                         e.id.c_str());
                        continue;
                    }
                    throw std::runtime_error("missing skin image: " + e.id);
                }
                if (e.range && e.position && initial == Screen::Game) {
                    auto part = e;
                    part.y -= int(e.range * target.scaleY) * e.position /
                              target.scaleY;
                    target.draw(sheet, part);
                    continue;
                }
                target.draw(sheet, e);
            }
            cairo_surface_mark_dirty(canvas.buffer.get());
            if (initial == Screen::Result && s.rival) {
                // A stopped run can have a positive gap even though it was abandoned.
                if (s.rival->early) {
                    canvas.box(870, 150, 180, 48, prism::panel);
                    canvas.label(886, 184, 28, "Early exit", prism::text);
                }
                if (s.matchPending) {
                    int y = s.rival->early ? 198 : 150;
                    canvas.box(810, y, 300, 48, prism::panel);
                    canvas.label(826, y + 34, 28, "Unsaved matches",
                                 prism::warning);
                }
            }
            if (initial == Screen::Result && s.replayError)
                canvas.label(25, 130, 32, "Replay save failed. Try again.");
            if (initial == Screen::Result && s.unsaved)
                canvas.label(25, 90, 32, "Score save failed");
            if (initial == Screen::Game && s.adjusting && s.now < 0 &&
                !s.ready && !skin.visible("laneframe")) {
                canvas.box(760, 565, 740, 60, prism::panel);
                canvas.label(780, 606, 30,
                             "Release START and SELECT to continue");
            }
            if (initial == Screen::Game && s.showAmounts)
                amounts(canvas, skin, v, t.durationAt(display, speed, cover));
            if (s.loss) {
                canvas.box(0, 0, 1920, 65, 0x962235);
                canvas.label(25, 45, 32, "Late input or audio loss");
            }
            overlay();
            if (gpu) {
                if (sink) {
                    auto pixels = gpu->read();
                    sink(pixels, skin);
                } else
                    gpu->present();
            } else if (sink) {
                cairo_surface_flush(canvas.buffer.get());
                sink({reinterpret_cast<const uint32_t *>(
                          cairo_image_surface_get_data(canvas.buffer.get())),
                      size_t(size.x) * size.y},
                     skin);
            } else
                canvas.present(pixels, area, size);
            if (initial == Screen::Result) {
                targets.clear();
                // Ignore an oversized hit list instead of passing a click through
                // an omitted control to a save button behind it.
                for (auto &e : skin.items()) {
                    if (!e.action)
                        continue;
                    if (targets.size() == 4096) {
                        targets.clear();
                        break;
                    }
                    targets.push_back(
                        {{e.x / 1920, e.y / 1080, e.w / 1920, e.h / 1080},
                         e.action});
                }
                std::lock_guard lock(mutex);
                buttons.swap(targets);
            }
            ready = true;
            if (!sink || initial == Screen::Game) {
                const auto finished = Clock::now();
                if (!sink)
                    milliHz = refreshMilliHz.load();
                auto wake = finished;
                if (sink || presentationOptions.sync)
                    wake = epoch + (gpu && !sink
                                        ? swaps.wake(started - epoch,
                                                     finished - epoch, milliHz)
                                        : nextFrame(started - epoch,
                                                    finished - epoch, milliHz));
                if (!sink && presentationOptions.cap)
                    wake = std::max(
                        wake,
                        epoch + nextFrame(started - epoch, finished - epoch,
                                          presentationOptions.cap * 1000));
                if (initial != Screen::Game)
                    wake =
                        std::max(wake, started + std::chrono::milliseconds(12));
                if (wake > finished)
                    std::this_thread::sleep_until(wake);
            } else {
                std::this_thread::sleep_for(std::chrono::milliseconds(12));
            }
        }
    } catch (const std::exception &e) {
        std::fprintf(stderr, "Stage: %s\n", e.what());
        failed = true;
    }
}
} // namespace play
