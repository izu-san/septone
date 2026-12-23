#include "stage.hpp"
#include "prism.hpp"
#include "selection.hpp"
#include "sprite.hpp"
#include "video.hpp"
#include <algorithm>
#include <cairo-xcb.h>
#include <charconv>
#include <numbers>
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
  Canvas(uint32_t window, SDL_Point size)
      : buffer(cairo_image_surface_create(CAIRO_FORMAT_RGB24, size.x, size.y),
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
    std::unique_ptr<xcb_get_window_attributes_reply_t, decltype(&free)> attr(
        xcb_get_window_attributes_reply(x, xcb_get_window_attributes(x, window),
                                        nullptr),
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
            output.reset(
                cairo_xcb_surface_create(x, window, v.data, size.x, size.y));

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
  void present() {
    Context dst(cairo_create(output.get()), cairo_destroy);
    cairo_set_source_surface(dst.get(), buffer.get(), 0, 0);
    cairo_paint(dst.get());
    cairo_surface_flush(output.get());
    if (cairo_status(c) || cairo_status(dst.get()) ||
        xcb_flush(connection.get()) <= 0)
      throw std::runtime_error("display failed");
  }
  void box(double x, double y, double w, double h, unsigned color,
           double alpha = 1) {
    cairo_set_source_rgba(c, (color >> 16) / 255., ((color >> 8) & 255) / 255.,
                          (color & 255) / 255., alpha);
    cairo_rectangle(c, x, y, w, h);
    cairo_fill(c);
  }
  void label(int x, int y, int size, const std::string &text) {
    cairo_set_font_size(c, size);
    cairo_move_to(c, x, y);
    cairo_set_source_rgb(c, 1, 1, 1);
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
void graph(Canvas &canvas, const Element &e, const Snapshot::Graph &levels,
           int active) {
  if (!e.tint.a)
    return;
  std::array<unsigned, 24> colors{};
  std::string_view rest = e.text;
  for (auto &color : colors) {
    auto token = rest.substr(0, rest.find(','));
    if (token.size() != 6 ||
        std::from_chars(token.data(), token.data() + 6, color, 16).ec !=
            std::errc{})
      return;
    color = (((color >> 16) * e.tint.r / 255) << 16) |
            ((((color >> 8) & 255) * e.tint.g / 255) << 8) |
            ((color & 255) * e.tint.b / 255);
    rest.remove_prefix(std::min(rest.size(), token.size() + 1));
  }
  const double border = active == 0 ? 60 : active < 3 ? 80 : 0;
  double line = 1080 - e.y;
  double h = e.h * border / 100;
  auto c = canvas.c;
  cairo_save(c);
  if (e.clip.w > 0 && e.clip.h > 0) {
    cairo_rectangle(c, e.clip.x, 1080 - e.clip.y - e.clip.h, e.clip.w,
                    e.clip.h);
    cairo_clip(c);
  }
  if (e.tint.a < 255)
    cairo_push_group(c);
  else if (e.blend == 2)
    cairo_set_operator(c, CAIRO_OPERATOR_ADD);
  canvas.box(e.x, line - h, e.w, h, colors[active * 4 + 3]);
  canvas.box(e.x, line - e.h, e.w, e.h - h, colors[active * 4 + 1]);
  cairo_rectangle(c, e.x, line - e.h, e.w, e.h);
  cairo_clip(c);
  for (size_t i = 1; i < levels.size(); ++i) {
    auto color = colors[active * 4 + (levels[i][active] < border ? 2 : 0)];
    cairo_set_source_rgb(c, (color >> 16) / 255., ((color >> 8) & 255) / 255.,
                         (color & 255) / 255.);
    cairo_move_to(c, e.x + e.w * (i - 1) / 499.,
                  line - e.h * levels[i - 1][active] / 100);
    cairo_line_to(c, e.x + e.w * i / 499.,
                  line - e.h * levels[i][active] / 100);
    cairo_stroke(c);
  }
  if (e.tint.a < 255) {
    cairo_pop_group_to_source(c);
    if (e.blend == 2)
      cairo_set_operator(c, CAIRO_OPERATOR_ADD);
    cairo_paint_with_alpha(c, e.tint.a / 255.);
  }
  cairo_restore(c);
}
} // namespace
void Stage::draw(std::stop_token stop, uint32_t id, const fs::path &root,
                 const fs::path &dir, const Timeline &t, bms::Mapping mapping,
                 size_t warnings, Sink sink, SDL_Point size) {
  try {
    if (size.x <= 0 || size.y <= 0 || size.x > 8192 || size.y > 8192)
      throw std::invalid_argument("invalid capture size");
    Canvas canvas(sink ? 0 : id, size);
    Snapshot start;
    {
      std::lock_guard lock(mutex);
      start = state;
    }
    auto initial = start.screen;

    std::map<std::string, Element> items;
    start.scores.breaks = start.skin.counts[3] + start.skin.counts[4];
    Selection skin(
        root / (initial == Screen::Game     ? "WMII_FHD/play/play7ac.luaskin"
                : initial == Screen::Decide ? "Luxe_Flat/decide/decide.json"
                                            : "WMII_FHD/result/result.luaskin"),
        {}, start.scores,
        {.decorationSeed = sink && initial == Screen::Result
                               ? std::optional<uint32_t>(42)
                               : std::nullopt});
    timing = skin.timing;
    std::map<std::string, skin::Sheet> sheets;
    std::set<std::string> missing;
    skin::Target target{reinterpret_cast<uint32_t *>(
                            cairo_image_surface_get_data(canvas.buffer.get())),
                        size.x,
                        size.y,
                        cairo_image_surface_get_stride(canvas.buffer.get()) / 4,
                        size.x / 1920.,
                        size.y / 1080.,
                        initial == Screen::Decide};
    TextRenderer text;
    skin.record.details = decided;
    if (sink)
      skin.trace.emplace();
    Video tracks[3];
    auto passed = t.notes.begin();
    std::array<const scoring::Note *, 8> holds{};
    while (!stop.stop_requested()) {
      Snapshot s;
      {
        std::lock_guard lock(mutex);
        s = state;
      }
      canvas.box(0, 0, 1920, 1080, 0);
      int ex = s.last ? s.last->ex : 0;
      int active = initial == Screen::Result ? s.graph
                   : s.last                  ? int(s.last->active)
                                             : s.options.view.gauge;
      int gauge = s.last ? int(s.last->levels[active]) : active < 3 ? 20 : 100;
      auto frame = s.skin;
      frame.ex = ex;
      frame.clear = s.lamp != scoring::Lamp::Failed;
      frame.combo = s.last ? s.last->combo : 0;
      frame.gauge = s.last ? s.last->levels[active] : gauge;
      frame.gaugeType = active;
      frame.notes = t.notes.size();
      const auto &view = s.options.view;
      frame.lamp = skinLamp(s.lamp);
      frame.bestLamp = s.scores.bestLamp;
      if (s.mode < 4)
        for (int i = 0; i < 7; ++i)
          frame.layout[mapping[i]] = i + 1;
      frame.unsaved = s.unsaved;
      frame.adjusting = s.adjusting;
      frame.bpm = int(std::clamp(t.segment(std::max<int64_t>(0, s.now)).running,
                                 0., 1000000.));
      auto elapsed = std::max<int64_t>(0, s.now + 500000);
      frame.progress =
          std::clamp(double(elapsed) / (t.finish + 500000), 0., 1.);
      frame.remaining =
          std::max<int64_t>(0, t.finish + 500000 - elapsed + 999999) / 1000000;
      const auto &v = view;
      double cover = v.sudden ? v.cover / 1000. : 0;
      double speed =
          v.fix ? std::clamp(240000. * (1 - cover) / t.base[v.fix] / v.duration,
                             .01, 20.)
                : v.speed / 100.;
      frame.speed = std::lround(speed * 100);
      if (initial == Screen::Game) {
        auto scene = [&](int64_t song) { return s.sceneTime(song); };
        if (s.last) {
          frame.grade = int(s.last->grade);
          frame.judgment = scene(s.last->time);
          if (frame.grade <= 1)
            frame.increase = frame.judgment + 1;
        }
        if (frame.fullCombo)
          frame.fullCombo = scene(frame.fullCombo - 1) + 1;
        if (frame.maximum)
          frame.maximum = scene(frame.maximum - 1) + 1;
        for (int i = 0; i < 8; ++i) {
          if (auto time = s.skin.bombs[i])
            frame.bombs[mapping[i]] = scene(time - 1) + 1;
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
      skin.sample(frame, 0, view, !s.hidden);
      items.clear();
      cairo_surface_flush(canvas.buffer.get());
      for (const auto &e : skin.items())
        if (e.id.starts_with("@lane:"))
          items[e.id.substr(6)] = e;
      auto drawBga = [&](const Element &screen) {
        auto cues = t.at(s.now, s.miss);
        Image images[3];
        for (int i = 0; i < 3; i++)
          images[i] = tracks[i].sample(cues[i], s.now, t, dir, i == 1);
        canvas.box(screen.x, 1080 - screen.y - screen.h, screen.w, screen.h, 0);
        if (!s.hidden) {
          if (images[2])
            canvas.picture(images[2], screen);
          else
            for (int i = 0; i < 2; i++)
              canvas.picture(images[i], screen);
        }
      };
      auto drawNotes = [&] {
        double lift = v.lifted ? v.lift / 1000. : 0;
        auto display = std::max<int64_t>(0, s.now) + v.offset * 1000;
        double start = t.distance(display);
        auto offset = [&](int64_t us) {
          return (t.distance(us) - start) * speed;
        };
        for (int i = 0; i < 8; i++) {
          auto &lane = items.at("lane" + number(i + 1));
          auto line = 1080 - lane.y - lane.h * lift;
          if (v.assist & 4) {
            for (int ms : {220, 150, 60, 20}) {
              auto d = offset(display +
                              (ms + (i == 7 ? 10 : 0)) * 10 * t.rules.rank);
              double h = lane.h * (1 - lift) * std::min(d, 1 - cover);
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
          for (auto it = std::ranges::upper_bound(t.scroll, display, {},
                                                  &Timeline::Segment::time);
               it != t.scroll.end() && offset(it->time) < 1 - cover; ++it) {
            auto &lane = items.at("lane1");
            canvas.label(lane.x,
                         1080 - lane.y -
                             lane.h * (lift + (1 - lift) * offset(it->time)),
                         18, it->bpm ? std::format("{:.1f}", it->bpm) : "STOP");
          }
        }
        cairo_surface_flush(canvas.buffer.get());
        auto first = std::ranges::lower_bound(t.notes, display, {},
                                              &scoring::Note::start);
        // Include holds whose heads have passed the line.
        auto note = [&](const scoring::Note &n) {
          auto i = mapping[n.lane];
          auto &lane = items.at("lane" + number(i + 1));
          auto y = [&](int64_t time) {
            return lane.y +
                   lane.h *
                       (lift + (1 - lift) * std::clamp(offset(time), 0., 1.));
          };
          auto tile = [&](std::string kind, double pos, double height = 0) {
            auto it = items.find(kind + number(i + 1));
            if (it == items.end() || it->second.path.empty())
              return;
            auto e = it->second;
            e.y = pos;
            if (height > 0)
              e.h = height;
            e.clip = {lane.x, float(lane.y + lane.h * lift), lane.w,
                      float(lane.h * (1 - lift))};
            auto &sheet = sheets.try_emplace(e.path, e.path).first->second;
            if (sheet.pixels.empty()) {
              if (missing.insert(e.path).second)
                std::fprintf(stderr, "Missing lane sheet for %s\n",
                             e.id.c_str());
              return;
            }
            target.draw(sheet, e);
          };
          auto bottom = y(n.start);
          if ((v.assist & 16) && s.last &&
              s.last->note == size_t(&n - t.notes.data()) &&
              items.contains("processed" + number(i + 1))) {
            tile("processed", bottom);
            return;
          }
          if (n.end) {
            auto top = y(*n.end);
            if (top > bottom)
              tile(s.activeHold(i, size_t(&n - t.notes.data())) &&
                           items.contains("lnactive" + number(i + 1))
                       ? "lnactive"
                       : "lnbody",
                   bottom, top - bottom);
            tile("lnend", top);
            tile("lnstart", bottom);
          } else
            tile("note", bottom);
        };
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
        for (auto it = first; it != t.notes.end() && offset(it->start) <= 1;
             ++it)
          note(*it);
      };
      for (auto &e : skin.items()) {
        if (e.id.starts_with("@lane:"))
          continue;
        if (e.id == "@notes" && initial == Screen::Game) {
          cairo_surface_mark_dirty(canvas.buffer.get());
          drawNotes();
          cairo_surface_mark_dirty(canvas.buffer.get());
          continue;
        }
        if (e.id == "bga" && initial == Screen::Game) {
          cairo_surface_mark_dirty(canvas.buffer.get());
          drawBga(e);
          cairo_surface_flush(canvas.buffer.get());
          continue;
        }
        if (e.id == "@gaugegraph") {
          cairo_surface_mark_dirty(canvas.buffer.get());
          if (s.levels)
            graph(canvas, e, *s.levels, active);
          cairo_surface_flush(canvas.buffer.get());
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
        auto &sheet = sheets.try_emplace(path, path).first->second;
        if (sheet.pixels.empty()) {
          if (e.id != "bg") {
            if (missing.insert(path).second)
              std::fprintf(stderr, "Missing skin sheet for %s\n", e.id.c_str());
            continue;
          }
          throw std::runtime_error("missing skin image: " + e.id);
        }
        target.draw(sheet, e);
      }
      cairo_surface_mark_dirty(canvas.buffer.get());
      if (initial == Screen::Result && s.unsaved)
        canvas.label(25, 90, 32, "Score save failed");
      if (initial == Screen::Game && s.adjusting && s.now < 0 && !s.ready) {
        canvas.box(760, 565, 740, 60, prism::panel);
        canvas.label(780, 606, 30, "Release START and SELECT to continue");
      }
      if (s.loss) {
        canvas.box(0, 0, 1920, 65, 0x962235);
        canvas.label(25, 45, 32, "Late input or audio loss");
      }
      if (sink) {
        cairo_surface_flush(canvas.buffer.get());
        sink({reinterpret_cast<const uint32_t *>(
                  cairo_image_surface_get_data(canvas.buffer.get())),
              size_t(size.x) * size.y},
             skin);
      } else
        canvas.present();
      ready = true;
      std::this_thread::sleep_for(std::chrono::milliseconds(12));
    }
  } catch (const std::exception &e) {
    std::fprintf(stderr, "Stage: %s\n", e.what());
    failed = true;
  }
}
} // namespace play
