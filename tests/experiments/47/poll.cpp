// Isolated software comparison. No physical input, display or device.
#include "audio.hpp"
#include "video.hpp"
#include <SDL3/SDL.h>
#include <cairo.h>
#include <iostream>
#include <random>
using namespace std::chrono;
using namespace std::chrono_literals;
using Clock = steady_clock;
using Samples = std::vector<int64_t>;

static int64_t us(Clock::time_point at) {
    return duration_cast<microseconds>(at.time_since_epoch()).count();
}

static void report(const char *name, Samples &values) {
    std::ranges::sort(values);
    auto n = values.size();
    auto median = (values[(n - 1) / 2] + values[n / 2]) / 2.;
    auto tail = values[n - n / 100 - 1];
    std::cout << " " << name << "=" << median << "/" << tail << "/" << values.back() << "/"
              << tail - median;
}

int main(int argc, char **argv) {
    if (argc != 4 || !SDL_Init(SDL_INIT_EVENTS)) {
        return 2;
    }

    unsigned delay =
        std::string_view(argv[1]) == "base" ? 2 : audio::pollDelayMs(true, false, false);
    bool video = std::string_view(argv[2]) == "on";
    bool stall = std::string_view(argv[3]) == "stall";
    play::Timeline timeline(bms::parse("#BPM 120\n#BMP01 load.mp4\n#00004:01\n#00119:01", 0, true));
    audio::Song song;
    std::vector<float> pilot(48000 * 2 * 10), pulse(240);
    for (size_t i = 1; i < pilot.size(); i += 2) {
        pilot[i] = .125f;
    }
    for (size_t i = 0; i < pulse.size(); i += 2) {
        pulse[i] = .03125f;
    }
    song.bgm.emplace_back(0, pilot);
    for (int i = 0; i < 8; ++i) {
        song.keys[i][0] = {pulse};
    }
    auto trace = std::make_unique<audio::LatencyTrace>();
    audio::Engine engine(song, false, trace.get());
    Samples inject, polls, frames, delivery, queue, first, dispatch;
    std::array<std::atomic<int64_t>, 2000> stamps{};
    std::array<int, 1000> spacing{};
    std::mt19937 random(45);
    for (auto &dt : spacing) {
        dt = 3000 + random() % 4001;
    }
    auto cpu = std::clock();
    auto start = Clock::now() + 50ms;
    auto begin = start + 1s;
    auto freeze = begin;
    for (int i = 0; i < 100; ++i) {
        freeze += microseconds(spacing[i]);
    }
    unsigned gaps = 0, misses = 0, decoded = 0;
    int64_t worst = 0;
    std::jthread output([&](std::stop_token stop) {
        std::array<float, 512> block;
        for (int64_t i = 0; !stop.stop_requested(); ++i) {
            auto at = start + microseconds(i * 256000 / 48);
            std::this_thread::sleep_until(at);
            engine.mix(block, us(at) + 5334);
            auto elapsed = us(Clock::now()) - us(at);
            worst = std::max(worst, elapsed);
            misses += elapsed > 5333;
            for (size_t j = 1; j < block.size(); j += 2) {
                gaps += block[j] != .125f;
            }
        }
    });
    std::jthread render([&](std::stop_token stop) {
        auto surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 640, 360);
        auto cr = cairo_create(surface);
        play::Video movie;
        play::Image last;
        auto previous = start;
        bool paused = false;
        for (auto at = start; !stop.stop_requested(); at += 16667us) {
            if (stall && !paused && at >= freeze) {
                paused = true;
                at += 2s;
            }
            std::this_thread::sleep_until(at);
            auto now = Clock::now();
            if (now >= begin) {
                frames.push_back(us(now) - us(previous));
            }
            previous = now;
            cairo_set_source_rgb(cr, 0, 0, 0);
            cairo_paint(cr);
            if (video) {
                auto image =
                    movie.sample(play::Cue{0, 1}, us(now) - us(start), timeline, ".", false);
                if (image && image != last) {
                    ++decoded;
                    last = image;
                }
                if (image) {
                    auto source = cairo_image_surface_create_for_data(
                        reinterpret_cast<unsigned char *>(image->data.data()), CAIRO_FORMAT_ARGB32,
                        image->width, image->height, image->width * 4);
                    cairo_set_source_surface(cr, source, 0, 0);
                    cairo_paint(cr);
                    cairo_set_source_rgb(cr, 0, 0, 0);
                    cairo_surface_destroy(source);
                }
            }
            cairo_set_source_rgb(cr, 1, 1, 1);
            for (int lane = 0; lane < 8; ++lane) {
                cairo_rectangle(cr, lane * 80, (us(now) / 1000 + lane * 31) % 360, 70, 8);
            }
            cairo_fill(cr);
        }
        cairo_destroy(cr);
        cairo_surface_destroy(surface);
    });
    std::atomic<bool> failed{};
    std::jthread producer([&] {
        auto at = begin;
        for (int i = 0; i < 2000; ++i) {
            auto dt = spacing[i / 2];
            auto target = at + microseconds(i % 2 ? dt / 2 : 0);
            std::this_thread::sleep_until(target);
            SDL_Event e{};
            e.type = SDL_EVENT_USER;
            e.user.code = i;
            stamps[i] = us(Clock::now());
            if (!SDL_PushEvent(&e)) {
                failed = true;
            }
            inject.push_back(stamps[i] - us(target));
            if (i % 2) {
                at += microseconds(dt);
            }
        }
    });
    auto prev = Clock::now();
    int next = 0;
    while (next < 2000 && Clock::now() < start + 9s && !failed) {
        auto now = Clock::now();
        if (now >= begin) {
            polls.push_back(us(now) - us(prev));
        }
        prev = now;
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type != SDL_EVENT_USER) {
                continue;
            }

            if (e.user.code != next || next >= 2000) {
                failed = true;
                break;
            }

            bool scratch = next / 2 % 2;
            for (int lane = scratch ? 7 : 0; lane < (scratch ? 8 : 7); ++lane) {
                engine.edge(lane, next % 2, stamps[next], 0);
            }
            ++next;
        }
        SDL_Delay(delay);
    }
    producer.join();
    SDL_Delay(50);
    output.request_stop();
    render.request_stop();
    output.join();
    render.join();
    SDL_Quit();
    if (failed || next != 2000 || trace->count != 4000 || trace->dropped || frames.empty() ||
        polls.empty()) {
        return 3;
    }

    for (unsigned i = 0; i < trace->count; ++i) {
        auto &e = trace->events[i];
        auto &m = trace->mixed[i];
        if (!m.complete || !e.accepted || e.lane != int(i % 8) ||
            e.captureUs != stamps[4 * (i / 8) + 2 * (i % 8 == 7)]) {
            return 4;
        }

        delivery.push_back(e.dispatchUs - e.captureUs);
        dispatch.push_back(e.enqueueUs - e.dispatchUs);
        queue.push_back(m.consumedUs - e.enqueueUs);
        first.push_back(m.presentationUs + int64_t(m.offset) * 1000 / 48 - e.captureUs);
    }
    std::cout << delay << " " << video << " " << stall
              << " cpu=" << double(std::clock() - cpu) / CLOCKS_PER_SEC << " decoded=" << decoded
              << " gaps=" << gaps << " misses=" << misses << " worst=" << worst
              << " late=" << trace->lateAudition;
    report("delivery", delivery);
    report("dispatch", dispatch);
    report("queue", queue);
    report("first", first);
    report("poll", polls);
    report("inject", inject);
    report("frame", frames);
    std::cout << std::endl;
    return gaps || misses || engine.lost || trace->voiceLoss || trace->rejected ||
           (video && decoded < 100) || (stall && frames.back() < 2000000);
}
