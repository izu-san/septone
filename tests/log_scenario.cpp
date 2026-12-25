#include "diagnostics.hpp"
#include "session_state.hpp"
#include <algorithm>
#include <chrono>
#include <array>
#include <filesystem>
#include <utility>
#include <iostream>
#include <string>
#include <vector>

// Standalone process so that fork precedes SDL and worker creation.
namespace {
void exercise() {
    play::ScoreSaves saves(".");
    const std::filesystem::path path = "private-chart.bms", root = ".";
    bms::Source source{"#BPM 120\n#WAV01 private-sample.wav\n#00019:01\n", false};
    settings::Options options;
    const std::string id(64, 'a');
    diagnostics::beginAttempt();
    play::Session session({saves, nullptr, path, root, source, id, options, 0});
    session.next.screen = play::Screen::Game;
    session.reload();
    {
        std::array<float, 512> clip{};
        session.samples->keys[0][0] = {clip, clip, clip};
        play::Generation game(session);
        game.begin();
        std::array<float, 2> block{};
        game.attempt.engine.mix(block, 0);
        game.attempt.tick(100000);
        game.attempt.input(6, true, 0);
        game.attempt.engine.skippedBuffer();
        for (int i = 0; i < 260; ++i) {
            game.attempt.engine.auditionKey(0, false, 0, 0);
        }
        game.attempt.engine.mix(block, 0);
        game.stage.frameInterval(std::chrono::milliseconds(50));
        game.stage.frameInterval(std::chrono::milliseconds(51));
        game.health.sample();
        session.candidate.emplace();
        game.attempt.saveSlot = 0;
        game.saveReplay();
        session.candidate->utcSeconds = 1;
        game.attempt.saveSlot = 0;
        game.saveReplay();
        auto record =
            history::finish("song", 42, bms::Mode::Normal, bms::layout(bms::Mode::Normal, 0), false,
                            {}, bms::ChartRules{.rank = 100, .total = 300});
        saves.submit(game.s, std::move(record), 0);
    }
    session.logScreen();
    for (int i = 0; i < 50; ++i) {
        saves.leave();
    }
    course::Run run({.gauge = 6}, "private-version");
    run.withdraw();
    run.save(".");
    diagnostics::selection();
    run.save(std::filesystem::current_path() / "course.db");
    for (int i = 0; i < 3; ++i) {
        diagnostics::record("warn test repeated");
    }
}

void load() {
    using namespace std::chrono;
    audio::Song song;
    std::array<float, 512> samples{}, output{};
    samples.fill(.25f);
    song.keys[0][0] = {samples, samples, samples};
    audio::Engine engine(song);
    engine.mix(output, 0);
    std::vector<int64_t> times(10000);
    for (auto &t : times) {
        auto start = steady_clock::now();
        engine.auditionKey(0, false, 0, 0);
        engine.mix(output, 0);
        diagnostics::record("warn audio simulated", 1);
        t = duration_cast<nanoseconds>(steady_clock::now() - start).count();
    }

    for (int i = 0; i < 260; ++i) {
        engine.auditionKey(0, false, 0, 0);
    }
    engine.mix(output, 0);
    std::ranges::sort(times);
    std::cout << times[9899] << ' ' << engine.rejected << ' ' << engine.voiceLoss.load()
              << std::endl;
}
}

int main() {
    diagnostics::SessionLog log;
    std::string command;
    while (std::cin >> command) {
        if (command == "scenario") {
            exercise();
        }
        if (command == "burst") {
            load();
        }
        diagnostics::record("info test checkpoint");
        std::cout << "ready" << std::endl;
    }
    log.status = 0;
}
