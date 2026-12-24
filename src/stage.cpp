#include "stage.hpp"
#include "launch.hpp"
#include "frame.hpp"
#include "gpu.hpp"
#include "prism.hpp"
#include "result_graph.hpp"
#include "selection.hpp"
#include "stage_display.hpp"
#include <random>

namespace play {
namespace {
using detail::Canvas;
using detail::StageDisplay;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

std::string number(int v) {
    return std::to_string(v);
}

void amounts(Canvas &canvas, const Selection &skin, const settings::LaneView &v, int duration) {
    // Top of the graph column in the seven-key layout.
    constexpr int x = 550, y = 120, w = 270, h = 120;
    for (const auto &e : skin.items()) {
        if (e.kind != ElementKind::Lane && !e.id.starts_with("gauge") && e.id != "bga") {
            continue;
        }

        if (e.x < x + w && e.x + e.w > x && e.y < 1080 - y && e.y + e.h > 1080 - y - h) {
            return;
        }
    }
    canvas.box(x, y, w, h, prism::panel);
    auto row = [&](int index, const char *name, std::string value, unsigned color) {
        int baseline = y + 32 + index * 35;
        canvas.label(x + 12, baseline, 22, name, color);
        canvas.label(x + 106, baseline, 22, value, color);
    };
    row(0, "Cover", v.sudden ? number(v.effectiveCover()) : number(v.cover) + " Off", prism::text);
    row(1, "Lift", v.lifted ? number(v.effectiveLift()) : number(v.lift) + " Off", prism::text);
    row(2, "Green", number(int64_t(duration) * 3 / 5), prism::spectrum.front());
}

[[nodiscard]] int sceneIndex(const Snapshot &start) {
    // Skin profile slots follow the order in launch::stages, starting at one.
    constexpr int decide = 1, game = 2, result = 3, courseResult = 4;
    if (start.screen == Screen::Game) {
        return game;
    }

    if (start.screen == Screen::Decide) {
        return decide;
    }

    return start.course ? courseResult : result;
}

Snapshot snapshot(Stage &stage) {
    std::lock_guard lock(stage.mutex);
    return stage.state;
}

struct StageSkin {
    Stage &stage;
    const fs::path &root;
    bool sink;
    Snapshot start = snapshot(stage);
    const Screen initial = start.screen;
    const int scene = sceneIndex(start);
    SelectionStart options{.deferFirstSample = initial == Screen::Game,
                           .decorationSeed = sink && initial != Screen::Decide
                                                 ? std::optional<uint32_t>(42)
                                                 : std::nullopt,
                           .scene = skins::types[scene]};
    std::unique_ptr<Selection> loaded;
    bool comparisonUnavailable{};

    void open() {
        if (!sink && initial == Screen::Result && start.unsaved) {
            options.decorationSeed = std::random_device{}();
        }
        loaded = load(start.scores);
        stage.timing = loaded->timing;
    }

    std::unique_ptr<Selection> load(ResultScores scores) {
        scores.breaks = start.skin.counts[3] + start.skin.counts[4];
        auto skin = stage.configured ? stage.configured->load(scene, {}, scores, options)
                                     : std::make_unique<Selection>(root / launch::stages[scene - 1],
                                                                   fs::path{}, scores, options);
        skin->target = start.target;
        skin->record.details = stage.decided;
        if (sink) {
            skin->trace.emplace();
        }

        return skin;
    }

    Selection &refresh(const Snapshot &s) {
        // Some Result skins choose destinations from prior scores at load.
        if (initial == Screen::Result && start.unsaved && !s.unsaved) {
            try {
                loaded = load(s.scores);
            } catch (const std::exception &error) {
                comparisonUnavailable = true;
                std::fprintf(stderr, "Cannot refresh Result comparisons: %s\n", error.what());
            }
            start.unsaved = false;
        }
        return *loaded;
    }
};

struct StageRenderer {
    Stage &stage;
    StageSkin &scene;
    StageDisplay &output;
    const Timeline &t;
    const fs::path &dir;
    NoteRenderer notes;
    const Screen initial = scene.initial;
    Canvas &canvas = output.canvas;
    skin::Target &target = output.target;
    ResultGraphs plots;
    TextRenderer text;
    std::vector<Stage::Button> targets;
    Video tracks[3];
    std::weak_ptr<Pixels> uploaded[3];
    SwapGuard swaps;

    void drawBga(const Element &screen, const Snapshot &s) {
        auto *gpu = output.gpu;
        auto cues = t.at(s.now, s.miss);
        Image images[3];
        for (int i = 0; i < 3; i++) {
            images[i] = tracks[i].sample(cues[i], s.now, t, dir, i == 1);
        }
        static const skin::Sheet black(0xff000000u);
        if (gpu) {
            gpu->retain(black);
        }
        target.draw(black, screen);
        cairo_surface_mark_dirty(canvas.buffer.get());
        auto picture = [&](int i) {
            if (!images[i]) {
                return;
            }

            if (gpu) {
                const auto &frame = images[i];
                bool cached = uploaded[i].lock() == frame;
                gpu->picture(cached ? nullptr : frame->data.data(), frame->width, frame->height,
                             screen, i);
                uploaded[i] = frame;
            } else {
                canvas.picture(images[i], screen);
            }
        };
        if (!s.hidden) {
            if (images[2]) {
                picture(2);
            } else {
                for (int i = 0; i < 2; i++) {
                    picture(i);
                }
            }
        }
    }

    void decoration(const Element &e) {
        if (e.id == "-110") {
            static const skin::Sheet black(0xff000000u);
            target.draw(black, e);
        }

        if (e.id == "-100" && stage.decided && stage.decided->stage) {
            target.draw(*stage.decided->stage, e);
        }

        if (!e.text.empty()) {
            auto style = e.style;
            if (initial != Screen::Decide && e.vertex) {
                style.color = *e.vertex;
            }

            if (!style.box.w && !style.overflow) {
                style.box.w = 1920;
            }

            if (!style.box.h) {
                style.box.h = style.size;
                style.box.y -= style.size;
            }
            text.draw(e.text, style, target, e.clip);
        }
        output.sprite(e, initial);
    }

    void compose(const Selection &skin, const Snapshot &s, const Projection &projection) {
        cairo_surface_flush(canvas.buffer.get());
        notes.collect(skin);
        for (auto &e : skin.items()) {
            if (e.kind == ElementKind::Lane || e.kind == ElementKind::LaneCell) {
                continue;
            }

            if (e.kind == ElementKind::Notes && initial == Screen::Game) {
                cairo_surface_mark_dirty(canvas.buffer.get());
                notes.draw(output, s, projection);
                if (!stage.laneActive) {
                    stage.laneActive = true;
                }
                cairo_surface_mark_dirty(canvas.buffer.get());
                continue;
            }

            if (e.id == "bga" && initial == Screen::Game) {
                cairo_surface_mark_dirty(canvas.buffer.get());
                drawBga(e, s);
                cairo_surface_flush(canvas.buffer.get());
                continue;
            }

            if (e.kind == ElementKind::Timing || e.kind == ElementKind::Distribution) {
                if (s.judgments) {
                    plots.draw(target, e, t, s);
                }
                continue;
            }

            if (e.kind == ElementKind::GaugeGraph) {
                plots.gauge(target, e, s);
                continue;
            }
            decoration(e);
        }
    }

    void diagnostics(const Selection &skin, const Snapshot &s, const Projection &projection) {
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
                canvas.label(826, y + 34, 28, "Unsaved matches", prism::warning);
            }
        }

        if (initial == Screen::Result && s.replayError) {
            canvas.label(25, 130, 32, "Replay save failed. Try again.");
        }

        if (initial == Screen::Result && s.unsaved) {
            canvas.label(25, 90, 32, "Score save failed");
        }

        if (initial == Screen::Game && s.adjusting && s.now < 0 && !s.ready &&
            !skin.visible("laneframe")) {
            canvas.box(760, 565, 740, 60, prism::panel);
            canvas.label(780, 606, 30, "Release START and SELECT to continue");
        }

        if (initial == Screen::Game && s.showAmounts) {
            amounts(canvas, skin, s.options.view,
                    t.durationAt(projection.display, projection.speed, projection.cover));
        }

        if (s.loss) {
            canvas.box(0, 0, 1920, 65, 0x962235);
            canvas.label(25, 45, 32, "Late input or audio loss");
        }
    }

    void publish(const Selection &skin) {
        if (initial == Screen::Result) {
            targets.clear();
            // Ignore an oversized hit list instead of passing a click through
            // an omitted control to a save button behind it.
            for (auto &e : skin.items()) {
                if (!e.action) {
                    continue;
                }

                if (targets.size() == 4096) {
                    targets.clear();
                    break;
                }

                targets.push_back({{e.x / 1920, e.y / 1080, e.w / 1920, e.h / 1080}, e.action});
            }

            std::lock_guard lock(stage.mutex);
            stage.buttons.swap(targets);
        }
        stage.ready = true;
    }

    void pace(Clock::time_point epoch, Clock::time_point started, int milliHz) {
        const auto &sink = output.sink;
        const auto &presentationOptions = scene.start.options.display;
        const auto *gpu = output.gpu;
        if (!sink || initial == Screen::Game) {
            const auto finished = Clock::now();
            if (!sink) {
                milliHz = stage.refreshMilliHz.load();
            }

            auto wake = finished;
            if (sink || presentationOptions.sync) {
                wake =
                    epoch + (gpu && !sink ? swaps.wake(started - epoch, finished - epoch, milliHz)
                                          : nextFrame(started - epoch, finished - epoch, milliHz));
            }

            if (!sink && presentationOptions.cap) {
                wake = std::max(wake, epoch + nextFrame(started - epoch, finished - epoch,
                                                        presentationOptions.cap * 1000));
            }

            if (initial != Screen::Game) {
                wake = std::max(wake, started + std::chrono::milliseconds(12));
            }

            if (wake > finished) {
                std::this_thread::sleep_until(wake);
            }
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(12));
        }
    }

    void render(Snapshot &s, SDL_Point original) {
        auto &skin = scene.refresh(s);
        auto pixels = stage.output.load();
        if (pixels.x <= 0 || pixels.y <= 0) {
            pixels = original;
        }

        auto area = presentation::fit(pixels.x, pixels.y);
        output.begin(pixels, area);

        const auto projection =
            projectFrame(s, t, initial, notes.mapping, notes.readings, scene.comparisonUnavailable);
        s.graph = projection.graph;
        skin.rival = s.rival;
        skin.sample(projection.frame, 0, s.options.view, !s.hidden);
        if (!stage.ready) {
            stage.timing = skin.timing;
        }

        compose(skin, s, projection);
        diagnostics(skin, s, projection);
        output.present(pixels, area, skin);
        publish(skin);
    }

    void run(std::stop_token stop, SDL_Point original, int milliHz) {
        const auto epoch = Clock::now();
        while (!stop.stop_requested()) {
            const auto started = Clock::now();
            auto s = snapshot(stage);
            render(s, original);
            pace(epoch, started, milliHz);
        }
    }
};
} // namespace

int Stage::replayButton(float x, float y) {
    std::lock_guard lock(mutex);
    for (auto it = buttons.rbegin(); it != buttons.rend(); ++it) {
        auto r = it->rect;
        if (x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h) {
            return replay::button(it->action);
        }
    }

    return -1;
}

void Stage::draw(std::stop_token stop, uint32_t id, const fs::path &root, const fs::path &dir,
                 const Timeline &t, bms::Mapping mapping, Sink sink, SDL_Point size, int milliHz,
                 bool gpuCapture) {
    try {
        if (size.x <= 0 || size.y <= 0 || size.x > 8192 || size.y > 8192) {
            throw std::invalid_argument("invalid capture size");
        }

        // All graphics resources are created and unwound on this worker.
        StageSkin scene{*this, root, bool(sink)};
        auto original = size;
        if (!sink) {
            auto view = presentation::fit(size.x, size.y);
            size = {view.w, view.h};
        }
        scene.open();

        detail::Backend backend;
        if (scene.initial == Screen::Game && (!sink || gpuCapture) &&
            !backend.prepare(stop, id, size, scene.start.options.display.sync, bool(sink),
                             *scene.loaded)) {
            return;
        }

        StageDisplay outputFrame(backend, sink, size, id);
        StageRenderer renderer{*this, scene, outputFrame, t, dir, {t, mapping}};
        renderer.run(stop, original, milliHz);
    } catch (const std::exception &e) {
        std::fprintf(stderr, "Stage: %s\n", e.what());
        failed = true;
    }
}
} // namespace play
