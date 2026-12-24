#include "preview_renderer.hpp"
#include "stage.hpp"
#include <algorithm>
#include <cairo.h>
#include <fontconfig/fontconfig.h>
#include <fstream>
#include <iostream>
#include <map>
#include <nlohmann/json.hpp>

namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {
void save(const Selection &skin, SDL_Surface *surface, const std::string &name,
          bool dispatch = false) {
    if (name.empty() ||
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-") !=
            std::string::npos ||
        fs::exists(name + ".bmp") || fs::exists(name + ".json")) {
        throw std::runtime_error("unsafe or duplicate output name");
    }

    if (!surface || !SDL_SaveBMP(surface, (name + ".bmp").c_str())) {
        throw std::runtime_error(SDL_GetError());
    }

    Json objects = Json::array();
    for (const auto &e : skin.items()) {
        auto c = e.tint;
        objects.push_back({{"id", e.id},
                           {"box", {e.x, e.y, e.w, e.h}},
                           {"cell", {e.sx, e.sy, e.sw, e.sh}},
                           {"value", e.graphColors.empty() ? e.text : e.graphColors},
                           {"rgba", {c.r, c.g, c.b, c.a}}});
    }
    if (dispatch && skin.trace) {
        objects = Json::array();
        for (auto &e : *skin.trace) {
            objects.push_back({{"id", e.id},
                               {"box", e.box},
                               {"rgba", e.rgba},
                               {"cell", e.cells},
                               {"value", e.value}});
        }
    }
    std::ofstream out(name + ".json");
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out << objects;
    out.close();
}

void selection(const fs::path &root, SDL_Point size, const Json &frames) {
    settings::Frame target(SDL_CreateSurface(size.x, size.y, SDL_PIXELFORMAT_XRGB8888),
                           SDL_DestroySurface);
    if (!target) {
        throw std::runtime_error(SDL_GetError());
    }

    PreviewRenderer renderer(*target);
    const auto &first = frames.front();
    // Match Frames.setup. Song groups enter the track folder before the
    // first tick. The navigation group selects its root on that tick.
    auto start = first.at("ms").get<int64_t>() * 1000;
    bool rootSelected = first.contains("nav") || first.contains("returning");
    // Match beatoraja.py's two separately decoded, freshly indexed charts
    // and the explicit ContainerBar tree in Frames.setup.
    auto firstSource = bms::source(fs::path(REFERENCE_DIR) / "taps.bms");
    auto secondSource = firstSource;
    secondSource.bytes.replace(secondSource.bytes.find("Eight taps"), 10, "Second song");
    if (first.contains("variation")) {
        secondSource = bms::source(fs::path(REFERENCE_DIR) / "frames/variation.bms");
    }
    auto snapshot = fs::path(REFERENCE_DIR) / "frames/folders.tsv";
    bool table = first.contains("table");
    if (table) {
        snapshot = "table.tsv";
        std::ofstream out(snapshot);
        out.exceptions(std::ios::badbit | std::ios::failbit);
        out << "Folder\tSeven\tEight taps\t0123456789abcdef0123456789abcdef\t-\n"
               "Folder\tSeven\tZ \u661f\u7a7a - A long multilingual title across "
               "the entire selection bar\t0123456789abcdef0123456789abcdef\t-\n";
    }
    Selection skin(
        root / "Luxe_Flat/music_select.luaskin", snapshot, {},
        {start,
         rootSelected ? 0u : 2u,
         rootSelected ? start : 0,
         1704067200,
         {{SongDetails(firstSource.decode(42, true)), true},
          {SongDetails(secondSource.decode(42, true)), true}},
         table ? std::vector<std::string>{} : std::vector<std::string>{"Folder", "Folder\tSeven"},
         start == 0});
    if (first.contains("returning")) {
        skin.record.details = skin.catalog.front().details;
    }
    if (table) {
        skin.catalog[1] = {};
    }
    if (first.contains("scored")) {
        skin.catalog[0].score = {.lamp = 5,
                                 .ex = 16,
                                 .bp = 0,
                                 .plays = 1,
                                 .clears = 1,
                                 .counts = {8},
                                 .combo = 8,
                                 .early = 0,
                                 .late = 0};
    }
    skin.totals = (first.contains("scored") || first.value("restarted", false))
                      ? history::Totals{1, 1, 8, 4}
                      : history::Totals{};
    skin.trace.emplace();
    std::map<std::string, SDL_Point> sizes;
    for (auto &f : frames) {
        if (f.contains("art")) {
            skin.catalog[0].details->stage = std::make_shared<skin::Sheet>(0xff225588u);
        }
        auto nav = f.value("nav", "");
        using Nav = Selection::Navigation;
        skin.sample({.us = f.at("ms").get<int64_t>() * 1000, .retained = f.contains("returning")},
                    f.value("panel", 0),
                    {.mode = bms::Mode::Random, .offset = f.value("offset", 0)}, true,
                    f.value("step", 0),
                    nav == "open"   ? Nav::Open
                    : nav == "back" ? Nav::Back
                                    : Nav::None);
        if (f.contains("folder") && skin.folder() != f.at("folder").get<bool>()) {
            throw std::runtime_error("unexpected folder state");
        }

        if (!renderer.present(skin)) {
            throw std::runtime_error(SDL_GetError());
        }

        save(skin, target.get(), f.at("name"));
        Json objects = Json::array();
        for (const auto &object : *skin.trace) {
            auto cells = object.cells;
            if (!object.path.empty() && (cells[2] < 0 || cells[3] < 0)) {
                auto [it, added] = sizes.try_emplace(object.path);
                if (added) {
                    skin::Sheet image(object.path);
                    it->second = {image.width, image.height};
                }
                if (cells[2] < 0) {
                    cells[2] = it->second.x;
                }
                if (cells[3] < 0) {
                    cells[3] = it->second.y;
                }
            }
            objects.push_back({{"id", object.id},
                               {"box", object.box},
                               {"rgba", object.rgba},
                               {"cell", cells},
                               {"value", object.value}});
        }
        std::ofstream out(f.at("name").get<std::string>() + ".objects.json");
        out.exceptions(std::ios::badbit | std::ios::failbit);
        out << objects;
        out.close();
    }
}

void stageCapture(const fs::path &root, SDL_Point size, const Json &frames, play::Screen screen) {
    auto chart = bms::load(fs::path(REFERENCE_DIR) / "taps.bms", 0, true);
    auto mapping = play::arrange(chart, bms::Mode::Random, frames.front().value("seed", 42));
    play::Timeline timeline(chart);
    audio::Song silence;
    play::Attempt attempt(timeline, silence, mapping, {.mode = bms::Mode::Random, .gauge = 2});
    std::array<float, 2> output{};
    attempt.engine.mix(output, 0);
    {
        std::ifstream input(fs::path(REFERENCE_DIR) / "presses.txt");
        scoring::Edge edge{};
        while (input >> edge.lane >> edge.timeUs) {
            attempt.input(edge.lane, true, edge.timeUs);
            if (frames.front().value("fail", false)) {
                break;
            }
        }
    }
    attempt.tick(timeline.finishUs + 30000);
    const auto &result = attempt.result();

    auto last = [&](int64_t us) -> std::optional<scoring::Outcome> {
        std::optional<scoring::Outcome> outcome;
        for (auto &event : result.trace) {
            if (event.timeUs <= us) {
                outcome = event;
            }
        }
        return outcome;
    };
    play::Stage stage;
    auto &s = stage.state;
    stage.decided.emplace(chart, false);
    s.screen = screen;
    s.mode = s.options.view.mode = bms::Mode::Random;
    s.options.view.gauge = 2;
    if (screen == play::Screen::Result) {
        s.levels = attempt.view.levels;
        s.judgments = attempt.view.judgments;
        s.lamp = result.lamp;
        s.bp = std::ranges::count_if(result.trace,
                                     [](auto &e) { return e.grade >= scoring::Grade::Bad; });
        if (result.trace.empty() || s.bp != (frames.front().value("fail", false) ? 7 : 1)) {
            throw std::runtime_error("unexpected BP");
        }

        s.scores = {result.trace.back().ex, s.bp, -1, -1};
    }
    play::Flow flow;
    flow.begin(0);
    if (screen != play::Screen::Game) {
        Selection config(root / (screen == play::Screen::Decide
                                     ? "Luxe_Flat/decide/decide.json"
                                     : "WMII_FHD/result/result.luaskin"));
        flow.timing = config.timing;
    }
    size_t seen = 0;

    auto transition = play::Command::None;
    auto set = [&](const Json &f) {
        s.skin.restarted = f.value("restarted", false);
        s.skin.us = f.at("ms").get<int64_t>() * 1000;
        s.skin.ready = f.value("ready", -1LL) * 1000;
        s.skin.play = f.value("play", -1LL) * 1000;
        s.skin.fade = f.value("fade", -1LL) * 1000;
        s.ready = s.skin.ready >= 0;
        s.adjusting = f.value("adjust", false);
        s.options.view.cover = s.adjusting ? 300 : 200;

        s.now = screen == play::Screen::Result ? timeline.finishUs
                : s.skin.play < 0              ? -1
                                               : s.skin.us - s.skin.play - 500000;
        s.songOrigin = s.skin.us - s.now;
        s.last = last(s.now);
        s.advanceTimers(timeline, stage.laneActive);
        if (screen == play::Screen::Game && s.now >= 0) {
            s.held = 0;
            for (int lane = 0; lane < 8; ++lane) {
                if (auto press = attempt.view.skin.presses[lane]; press && press <= s.now + 1) {
                    s.held |= 1u << lane;
                }
            }
        }
        while (seen < result.trace.size() && result.trace[seen].timeUs <= s.now) {
            s.observe(result.trace[seen++], timeline);
        }
        if (screen != play::Screen::Game) {
            const std::map<std::string, settings::Action> actions{
                {"skip", settings::Key1}, {"cancel", settings::Leave}, {"graph", settings::Key6},
                {"exit", settings::Key1}, {"retry", settings::Key7},   {"reroll", settings::Key5}};
            const std::map<std::string, play::Command> commands{{"play", play::Command::Play},
                                                                {"leave", play::Command::Leave},
                                                                {"retry", play::Command::Retry},
                                                                {"reroll", play::Command::Reroll}};

            if (f.contains("press")) {
                flow.edge(s, actions.at(f.at("press")), true, false, s.skin.us);
            }
            auto expectedFade = s.skin.fade;
            s.skin.fade = -1;
            auto command = flow.advance(s, s.skin.us);
            transition = command;
            if (command != ((&f == &frames.back() && f.contains("command"))
                                ? commands.at(f.at("command"))
                                : play::Command::None)) {
                throw std::runtime_error("unexpected scene transition");
            }

            if (s.graph != f.value("graph", 2) ||
                std::max<int64_t>(expectedFade, -1) != flow.fade) {
                throw std::runtime_error("unexpected graph or fade");
            }
        }
    };
    size_t i = 0;
    // Frames.setup reaches play before the failure sequence is captured.
    Json preroll = Json::array();
    if (screen == play::Screen::Game && frames.front().value("fail", false)) {
        preroll = {{{"ms", 0}},
                   {{"ms", 3501}, {"ready", 3501}},
                   {{"ms", 4702}, {"ready", 3501}, {"play", 4702}}};
    }
    size_t warm = 0;
    set(preroll.empty() ? frames.at(i) : preroll.front());
    std::stop_source stop;
    stage.draw(
        stop.get_token(), 0, root, REFERENCE_DIR, timeline, mapping,
        [&](auto pixels, const Selection &skin) {
            if (warm < preroll.size()) {
                ++warm;
                set(warm < preroll.size() ? preroll.at(warm) : frames.at(i));
                return;
            }

            settings::Frame image(SDL_CreateSurfaceFrom(size.x, size.y, SDL_PIXELFORMAT_XRGB8888,
                                                        const_cast<uint32_t *>(pixels.data()),
                                                        size.x * 4),
                                  SDL_DestroySurface);
            save(skin, image.get(), frames.at(i).at("name"), true);
            if (++i == frames.size()) {
                stop.request_stop();
            } else {
                set(frames.at(i));
                if (transition != play::Command::None) {
                    stop.request_stop();
                }
            }
        },
        size, 144000, std::getenv("SEPTONE_GPU_CAPTURE") != nullptr);
    if (!stage.failed && transition != play::Command::None) {
        auto incoming = Json::array({{{"name", frames.at(i).at("name")}, {"ms", 0}}});
        incoming.front()["returning"] = true;
        incoming.front()["restarted"] = screen == play::Screen::Result;
        if (transition == play::Command::Reroll) {
            incoming.front()["seed"] = 43;
        }
        if (transition == play::Command::Leave) {
            selection(root, size, incoming);
        } else {
            stageCapture(root, size, incoming, play::Screen::Game);
        }
        ++i;
    }
    if (stage.failed || i != frames.size()) {
        throw std::runtime_error("incomplete stage capture");
    }

    if (screen != play::Screen::Game) {
        for (const auto &f : frames) {
            auto command = &f == &frames.back() ? transition : play::Command::None;
            std::ofstream out(f.at("name").get<std::string>() + ".scene");
            out.exceptions(std::ios::badbit | std::ios::failbit);
            if (command == play::Command::Leave) {
                out << "select\n0";
            } else if (command != play::Command::None) {
                out << "play\n0";
            } else {
                out << (screen == play::Screen::Decide ? "decide" : "result") << "\n"
                    << f.at("ms").get<int64_t>() * 1000;
            }
        }
    }
}
} // namespace

int main(int argc, char **argv) try {
    struct Cleanup {
        ~Cleanup() {
            cairo_debug_reset_static_data();
            FcFini();
        }
    } cleanup;

    if (argc != 4) {
        return 2;
    }

    SDL_Point size{std::stoi(argv[2]), std::stoi(argv[3])};
    if (size.x != 2560 || size.y != 1440) {
        return 2;
    }

    auto runs = Json::parse(std::cin);
    for (auto &run : runs) {
        auto &frames = run.at("frames");
        if (!frames.is_array() || frames.empty()) {
            return 2;
        }

        auto scene = run.at("scene");
        if (scene != "select" && scene != "result" && scene != "decide" && scene != "play") {
            return 2;
        }

        if (scene == "select") {
            selection(argv[1], size, frames);
        } else {
            stageCapture(argv[1], size, frames,
                         scene == "play"     ? play::Screen::Game
                         : scene == "result" ? play::Screen::Result
                                             : play::Screen::Decide);
        }
    }

} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
