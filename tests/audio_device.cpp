// Opt-in only. Inject events into this process, never the desktop.
#include "audio.hpp"
#include <SDL3/SDL.h>
#include <cstdlib>
#include <fstream>
#include <thread>
using namespace std::chrono_literals;

int main(int argc, char **argv) {
    if (!SDL_Init(SDL_INIT_EVENTS)) {
        return 1;
    }

    std::vector<std::pair<int, unsigned>> schedule;
    if (auto path = std::getenv("SEPTONE_PROBE_SCHEDULE")) {
        std::ifstream input(path);
        int interval;
        unsigned mask;
        while (input >> interval >> mask) {
            if (interval < 46000 || interval > 504000 || !mask || mask > 255 ||
                schedule.size() >= 1000) {
                return 2;
            }

            schedule.emplace_back(interval, mask);
        }
        if (!input.eof() || schedule.size() != 1000 || argc != 3) {
            return 2;
        }
    }
    bool failed = false;
    std::jthread inject([&](std::stop_token stop) {
        auto send = [&](SDL_Scancode code, bool down, uint64_t lead = 0) {
            SDL_Event e{};
            e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
            e.key.timestamp = SDL_GetTicksNS() + lead;
            e.key.scancode = code;
            e.key.down = down;
            if (!SDL_PushEvent(&e)) {
                failed = true;
            }
        };
        if (!schedule.empty()) {
            constexpr SDL_Scancode keys[]{SDL_SCANCODE_Z, SDL_SCANCODE_S, SDL_SCANCODE_X,
                                          SDL_SCANCODE_D, SDL_SCANCODE_C, SDL_SCANCODE_F,
                                          SDL_SCANCODE_V, SDL_SCANCODE_A};
            auto deadline = std::chrono::steady_clock::now() + 12s;
            auto wait = [&](auto until) {
                while (!stop.stop_requested() && std::chrono::steady_clock::now() < until) {
                    std::this_thread::sleep_until(
                        std::min(until, std::chrono::steady_clock::now() + 50ms));
                }
                return !stop.stop_requested();
            };
            int attack = 0;
            for (auto [interval, mask] : schedule) {
                if (!wait(deadline)) {
                    return;
                }

                if (++attack == 101 && std::getenv("SEPTONE_PROBE_STALL")) {
                    send(SDL_SCANCODE_SPACE, true);
                }
                for (bool down : {true, false}) {
                    if (!down && !wait(deadline + std::chrono::microseconds(interval / 2))) {
                        return;
                    }

                    for (unsigned lane = 0; lane < 8; ++lane) {
                        if (mask & (1u << lane)) {
                            send(keys[lane], down);
                        }
                    }
                }
                deadline += std::chrono::microseconds(interval);
            }
            if (wait(deadline + 1s)) {
                send(SDL_SCANCODE_ESCAPE, true);
            }
            return;
        }

        std::this_thread::sleep_for(700ms);
        send(SDL_SCANCODE_SPACE, true);
        std::this_thread::sleep_for(300ms);
        send(SDL_SCANCODE_V, true);
        std::this_thread::sleep_for(200ms);
        send(SDL_SCANCODE_V, false);
        std::this_thread::sleep_for(300ms);
        // Fill the command ring with future events and retry before they mature.
        for (int i = 0; i < 140; i++) {
            send(SDL_SCANCODE_V, true, 1000000000);
            send(SDL_SCANCODE_V, false, 1000000000);
        }
        std::this_thread::sleep_for(50ms);
        send(SDL_SCANCODE_R, true);
        std::this_thread::sleep_for(300ms);
        send(SDL_SCANCODE_V, true);
        std::this_thread::sleep_for(200ms);
        send(SDL_SCANCODE_V, false);
        std::this_thread::sleep_for(1000ms);
        send(SDL_SCANCODE_ESCAPE, true);
    });
    int result = audio::probe(argc, argv);
    inject.request_stop();
    inject.join();
    SDL_Quit();
    return failed ? 1 : result;
}
