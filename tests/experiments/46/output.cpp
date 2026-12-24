// Opt in only on an isolated graph with a synthetic sink named SinkB.
#include "device.hpp"
#include "latency.hpp"
#include <iostream>
using namespace audio;
int main(int argc, char **argv) try {
    if (argc != 2 || (std::string_view(argv[1]) != "128" &&
                      std::string_view(argv[1]) != "256"))
        return 2;
    Song song;
    std::vector<float> marker(480);
    for (size_t i = 0; i < marker.size(); i++)
        marker[i] = i % 96 < 48 ? 0.03125f : -0.03125f;
    song.keys[0][0] = {marker};
    LatencyFile trace;
    if (!trace.get())
        return 2;
    Engine engine(song, false, trace.get());
    Device dev(engine);
    int frames = std::atoi(argv[1]);
    dev.open("SinkB", frames);
    for (int i = 0; i < 105; i++) {
        SDL_Delay(100);
        trace.poll();
    }
    auto s = dev.read();
    std::cerr << s.rate << " " << s.graph << " " << s.quantum << " "
              << s.delayUs << " " << dev.frames << " " << dev.failed
              << std::endl;
    if (s.rate != 48000 || s.graph != 48000 || s.quantum != unsigned(frames) ||
        dev.failed)
        return 1;
    auto at = std::chrono::steady_clock::now();
    for (int i = 0; i < 1000; ++i) {
        int dt, mask;
        if (!(std::cin >> dt >> mask) || mask != 1 || dt < 496000 ||
            dt > 504000)
            return 2;
        trace.poll();
        engine.edge(0, false, capture(SDL_GetTicksNS(), &engine), 0);
        std::this_thread::sleep_until(at + std::chrono::microseconds(dt / 2));
        trace.poll();
        engine.edge(0, true, capture(SDL_GetTicksNS(), &engine), 0);
        at += std::chrono::microseconds(dt);
        std::this_thread::sleep_until(at);
    }
    std::cerr << dev.audible << " blocks audible\n";
    return dev.failed || engine.lost || !dev.audible;
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
