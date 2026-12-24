#include "device.hpp"
#include "latency.hpp"

namespace audio {
namespace {
using namespace std::chrono_literals;

struct Trace {
    unsigned generation;
    int lane;
    const char *action;
    int64_t us;
};

struct Display {
    std::atomic<unsigned> held{};
    std::atomic<bool> pause{}, failed{}, loss{};

    void draw(std::stop_token stop, xcb_window_t window, Device &device, LatencyTrace *trace) {
        std::unique_ptr<xcb_connection_t, decltype(&xcb_disconnect)> conn(
            xcb_connect(nullptr, nullptr), xcb_disconnect);
        auto c = conn.get();
        if (!c || xcb_connection_has_error(c)) {
            failed = true;
            return;
        }

        auto gc = xcb_generate_id(c);
        xcb_create_gc(c, gc, window, 0, nullptr);
        auto rect = [&](uint32_t color, int x, int y, int w, int h) {
            xcb_rectangle_t r{int16_t(x), int16_t(y), uint16_t(w), uint16_t(h)};
            xcb_change_gc(c, gc, XCB_GC_FOREGROUND, &color);
            xcb_poly_fill_rectangle(c, window, gc, 1, &r);
        };
        while (!stop.stop_requested()) {
            if (pause.exchange(false)) {
                auto frames = device.frames.load(), blocks = device.audible.load();
                std::fprintf(stderr, "Pausing rendering for 2 seconds\n");
                auto since = trace ? capture(SDL_GetTicksNS()) : 0;
                for (int i = 0; i < 200 && !stop.stop_requested(); ++i) {
                    std::this_thread::sleep_for(10ms);
                }

                if (trace) {
                    if (trace->stallCount < trace->stallsUs.size()) {
                        trace->stallsUs[trace->stallCount++] = {since, capture(SDL_GetTicksNS())};
                    } else {
                        trace->stallOverflow = true;
                    }
                }

                std::fprintf(stderr, "Pause delta %lld frames, %lld non-silent buffers\n",
                             (long long)(device.frames - frames),
                             (long long)(device.audible - blocks));
            }

            auto mask = held.load();
            bool warning = loss || device.engine.overloaded;
            rect(warning ? 0x902020 : 0x101520, 0, 0, 480, 120);
            for (int i = 0; i < 8; i++) {
                rect(mask & (1 << i) ? 0x52d5be : 0x34415a, i * 60 + 4, 8, 52, 84);
            }

            if (device.engine.active()) {
                rect(0xffca70, (device.frames / 120) % 460, 100, 20, 10);
            }

            if (xcb_flush(c) <= 0) {
                failed = true;
                return;
            }

            std::this_thread::sleep_for(16ms);
        }
    }
};

void run(const Song &song, const std::array<int, 26> &keys, int offset) {
    if (!SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "x11", SDL_HINT_OVERRIDE) ||
        !SDL_Init(SDL_INIT_VIDEO)) {
        throw std::runtime_error(SDL_GetError());
    }

    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Septone audio | Space pause | R retry | Esc exit", 480, 120, 0),
        SDL_DestroyWindow);
    if (!window) {
        throw std::runtime_error(SDL_GetError());
    }

    auto id = SDL_GetNumberProperty(SDL_GetWindowProperties(window.get()),
                                    SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
    if (!id) {
        throw std::runtime_error("X11 window unavailable");
    }

    LatencyFile recording;
    Engine engine(song, false, recording.get());
    Device device(engine);
    Display display;
    Ring<Trace> traces;
    std::atomic<unsigned> overflow{};
    std::jthread logger([&](std::stop_token stop) {
        while (true) {
            if (auto gen = overflow.exchange(0)) {
                std::fprintf(stderr, "Attempt %u audio command queue full\n", gen);
            }

            if (auto item = traces.front()) {
                std::printf("Attempt %u lane %d %s %lld us\n", item->generation, item->lane + 1,
                            item->action, (long long)item->us);
                std::fflush(stdout);
                traces.pop();
            } else if (stop.stop_requested()) {
                return;
            } else {
                std::this_thread::sleep_for(2ms);
            }
        }
    });
    device.open();
    std::jthread renderer(
        [&](std::stop_token stop) { display.draw(stop, id, device, recording.get()); });
    auto last = SDL_GetTicks();
    int64_t frames = 0;
    auto handle = [&](int lane, bool up, uint64_t stamp, bool focus = false) {
        unsigned bit = 1u << lane;
        if (bool(display.held & bit) != up) {
            return;
        }

        bool lost = engine.lost;
        if (auto us = engine.edge(lane, up, capture(stamp, &engine), offset, !focus)) {
            if (!lost && engine.lost) {
                overflow = engine.generation();
            }
            display.held ^= bit;
            if (!traces.push({engine.generation(), lane,
                              focus ? "focus-up"
                              : up  ? "up"
                                    : "down",
                              *us}) ||
                engine.lost) {
                display.loss = true;
            }
        }
    };
    bool warned = false, stalled = false;
    for (;;) {
        recording.poll();
        if (display.failed) {
            throw std::runtime_error("display connection failed");
        }

        if (device.frames != frames) {
            last = SDL_GetTicks();
            frames = device.frames;
        }
        bool timeout = SDL_GetTicks() - last > 5000;
        if (device.failed || (timeout && !frames)) {
            throw std::runtime_error("PipeWire playback unavailable");
        }

        if (timeout && !stalled) {
            stalled = true;
            display.held = 0;
            display.loss = true;
            SDL_SetWindowTitle(window.get(), "Septone | Waiting for PipeWire | Esc exit");
        }

        if (stalled && !timeout) {
            stalled = false;
            warned = false;
        }

        if (!stalled && !warned && (display.loss || (engine.active() && engine.overloaded))) {
            warned = true;
            SDL_SetWindowTitle(window.get(), "Septone | Input, trace or audio lost | R retry");
        }
        SDL_Event e;
        if (!SDL_WaitEventTimeout(&e, 5)) {
            continue;
        }

        if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
            return;
        }

        if (stalled) {
            if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_ESCAPE) {
                return;
            }

            continue;
        }

        if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
            for (int i = 0; i < 8; i++) {
                handle(i, true, e.common.timestamp, true);
            }
        }

        if ((e.type != SDL_EVENT_KEY_DOWN && e.type != SDL_EVENT_KEY_UP) || e.key.repeat) {
            continue;
        }

        auto code = e.key.scancode;
        if (e.key.down) {
            if (code == SDL_SCANCODE_ESCAPE) {
                return;
            }

            if (code == SDL_SCANCODE_SPACE) {
                display.pause = true;
            }

            if (code == SDL_SCANCODE_R) {
                engine.retry();
                display.held = 0;
                display.loss = false;
                warned = false;
                SDL_SetWindowTitle(window.get(),
                                   "Septone audio | Space pause | R retry | Esc exit");
            }
        }

        if (code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_Z) {
            int lane = keys[code - SDL_SCANCODE_A];
            if (lane >= 0) {
                handle(lane, !e.key.down, e.key.timestamp);
            }
        }
    }
}
} // namespace

int probe(int argc, char **argv) {
    try {
        if (argc < 3 || argc > 5) {
            throw std::invalid_argument("Usage: septone --audio FILE [KEYS [OFFSET_US]]");
        }

        auto keys = bindings(argc >= 4 ? argv[3] : "zsxdcfva");
        int offset = 0;
        if (argc == 5) {
            std::string_view s = argv[4];
            auto [end, err] = std::from_chars(s.begin(), s.end(), offset);
            if (err != std::errc{} || end != s.end() || offset < -1000000 || offset > 1000000) {
                throw std::invalid_argument("invalid microsecond offset");
            }
        }

        std::filesystem::path path(argv[2]);
        auto song = prepare(bms::load(path, 0, true), path.parent_path());
        for (const auto &warning : song.warnings) {
            std::fprintf(stderr, "Warning: %s\n", warning.c_str());
        }
        run(song, keys, offset);
        return 0;
    } catch (const std::exception &ex) {
        std::fprintf(stderr, "%s: %s\n", argc >= 3 ? argv[2] : "audio", ex.what());
        return 1;
    }
}
} // namespace audio
