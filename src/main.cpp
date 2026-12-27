#include "audio.hpp"
#include "chart.hpp"
#include "diagnostics.hpp"
#include "glx_window.hpp"
#include "launch.hpp"
#include "selection.hpp"
#include "window.hpp"
#include <SDL3/SDL.h>
#include <charconv>
#include <cstdio>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
uint32_t seed(std::string_view s) {
    uint32_t value;
    auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
    if (ec != std::errc{} || end != s.data() + s.size()) {
        throw std::invalid_argument("expected an unsigned 32-bit decimal seed");
    }

    return value;
}

int prepare(int argc, char **argv) {
    if (argc < 6) {
        std::fprintf(stderr, "Usage: septone --prepare FILE BRANCH_SEED "
                             "NORMAL|MIRROR|RANDOM LANE_SEED [LANE_SEED ...]\n");
        return 1;
    }

    try {
        std::string_view name = argv[4];
        bms::Mode mode;
        if (name == "NORMAL") {
            mode = bms::Mode::Normal;
        } else if (name == "MIRROR") {
            mode = bms::Mode::Mirror;
        } else if (name == "RANDOM") {
            mode = bms::Mode::Random;
        } else {
            throw std::invalid_argument("unknown lane mode");
        }

        std::vector<uint32_t> lanes;
        for (int i = 5; i < argc; ++i) {
            lanes.push_back(seed(argv[i]));
        }

        const auto chart = bms::load(argv[2], seed(argv[3]));
        if (chart.playerWarning) {
            std::fprintf(stderr, "Warning: PLAYER disagrees with single-player channels\n");
        }

        if (chart.bmson) {
            const auto &p = *chart.bmson;
            std::printf("bmson: %u pulses per quarter, %zu sound events, %zu BGA events\n",
                        p.resolution, chart.timed.size(), chart.visuals.size());
        }
        size_t holds = 0, undefined = 0;
        for (const auto &note : chart.notes) {
            holds += note.end.has_value();
            undefined += !chart.wav.contains(note.sound);
            undefined += note.release && !chart.wav.contains(note.release);
        }

        std::printf("Notes: %zu, holds: %zu, undefined sound references: "
                    "%zu\nBranch choices:",
                    chart.notes.size(), holds, undefined);
        for (auto value : chart.choices) {
            std::printf(" %u", value);
        }

        std::puts("");
        for (auto laneSeed : lanes) {
            auto m = bms::layout(mode, laneSeed);
            const auto placed = bms::place(chart, m);
            std::printf("%s seed %u:", argv[4], laneSeed);
            for (int k = 0; k < 7; ++k) {
                std::printf(" %d", m[k] + 1);
            }

            std::printf(" S (%zu notes)\n", placed.size());
        }

        return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "%s: %s\n", argv[2], error.what());
        return 1;
    }
}

struct SdlLifetime {
    ~SdlLifetime() {
        SDL_Quit();
    }
};
} // namespace

int graphical(int argc, char **argv);

int main(int argc, char **argv) {
    if (argc >= 2 && std::string_view(argv[1]) == "--prepare") {
        return prepare(argc, argv);
    }

    if (argc >= 2 && std::string_view(argv[1]) == "--audio") {
        SdlLifetime sdl;
        return audio::probe(argc, argv);
    }

    diagnostics::SessionLog log;
    SdlLifetime sdl;
    log.status = graphical(argc, argv);
    return log.status;
}

int graphical(int argc, char **argv) {
    bool play = argc == 7 && std::string_view(argv[5]) == "--play" && argv[6][0];
    if (play || argc == 1) {
        skin::initializeX11();
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "x11");
    }

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        diagnostics::record("error startup sdl_video_init_check_driver_display");
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }

    diagnostics::record(std::string_view(SDL_GetCurrentVideoDriver()) == "x11"
                            ? diagnostics::Event{"info video x11"}
                            : diagnostics::Event{"info video other"});
    bool tables = (argc == 5 || play) && std::string_view(argv[3]) == "--tables" && argv[4][0];
    if (argc > 1 && ((!tables && argc != 3) || std::string_view(argv[1]) != "--skin")) {
        std::fprintf(stderr, "Usage: septone [--skin ENTRY [--tables FILE [--play SKIN_ROOT]]]\n");
        return 1;
    }

    try {
        if (!SDL_InitSubSystem(SDL_INIT_JOYSTICK)) {
            diagnostics::record("warn input joystick_init_disabled");
            std::fprintf(stderr, "Controller input unavailable.\n");
        }

        if (argc == 1) {
            return launch::daily();
        }

        diagnostics::record("info startup load_selection_skin_tables");
        Selection skin(argv[2], tables ? argv[4] : "");
        return run_window(&skin, play ? argv[6] : nullptr);
    } catch (const std::exception &error) {
        diagnostics::record("error startup selection_or_window_unknown");
        std::fprintf(stderr, "%s: %s\n", argc == 1 ? "Startup" : argv[2], error.what());
        return 1;
    }
}
