#include "audio.hpp"
#include "pcm_budget.hpp"
#include "sounds.hpp"
#include <fstream>
#include <gtest/gtest.h>
#include <sndfile.h>
#include <thread>
using namespace audio;

TEST(Audio, TextTiming) {
    auto c = bms::parse("#BPM 120\n#BPM01 60\n#STOP01 "
                        "48\n#00002:0.5\n#00008:0001\n#00009:0001\n#00001:0002\n#"
                        "00159:0102\n#00103:78",
                        0, true);
    ASSERT_EQ(c.timed.size(), 3);
    EXPECT_EQ(c.timed[0].timeUs, 500000);
    EXPECT_EQ(c.timed[1].timeUs, 2500000);
    EXPECT_EQ(c.timed[2].timeUs, 3500000);
    EXPECT_TRUE(c.timed[2].release);
    for (auto s : {"#00008:01", "#00009:01", "#00002:0", "#BPM nan", "#STOP01 -1", "#00003:ffx"}) {
        EXPECT_THROW(bms::parse(std::string("#BPM 120\n#00019:01\n") + s, 0, true),
                     std::runtime_error);
    }
    EXPECT_NO_THROW(prepare(c, "."));
}

TEST(Audio, Clock) {
    EXPECT_EQ(frame(10), 0);
    EXPECT_EQ(frame(11), 1);
    EXPECT_EQ(frame(-11), -1);
    EXPECT_EQ(frame(86400000000LL), 4147200000LL);
    EXPECT_EQ(origin(1000000, 441, 1, 44100, 480, 960), 1000000);
    EXPECT_EQ(bindings("abcdefgh")[7], 7);
    EXPECT_THROW(bindings("abcdefgr"), std::invalid_argument);
    EXPECT_THROW(bindings("aaaaaaaa"), std::invalid_argument);
}

TEST(Audio, Playback) {
    Song s;
    float samples[] = {.25, .25, .5, .5};
    s.bgm.push_back({1, {samples, 4}});
    s.keys[0][100] = {{samples, 2}};
    s.keys[0][300] = {{samples + 2, 2}};
    s.keys[8][300] = {{samples + 2, 2}};
    Engine e(s);
    float out[6];
    EXPECT_FALSE(e.edge(0, false, 1000, 0));
    e.mix(out, 1000);
    EXPECT_EQ(out[0], 0);
    EXPECT_EQ(out[2], .25);
    EXPECT_EQ(out[4], .5);
    EXPECT_EQ(e.edge(0, false, 1150, 50), 200);
    EXPECT_EQ(e.edge(0, true, 1100, 50), 200);
    e.mix(out, 1000);
    EXPECT_EQ(out[0], 0);
    EXPECT_EQ(out[4], 0);
    float next[10];
    e.mix(next, 1000);
    EXPECT_EQ(next[8], .75);
    for (int i = 0; i < 257; i++) {
        e.edge(0, false, 2000, 0);
    }
    EXPECT_TRUE(e.lost);
    e.retry();
    EXPECT_FALSE(e.edge(0, false, 2000, 0));
    e.mix(out, 3000);
    EXPECT_EQ(out[0], 0);
    EXPECT_EQ(out[2], .25);
    EXPECT_FALSE(e.lost);
    EXPECT_EQ(e.edge(0, true, 2900, 0), -100);
}

TEST(Audio, OverloadAndConcurrentRetry) {
    Song song;
    float sample[]{.001f, .001f};
    for (int i = 0; i < 1000; ++i) {
        song.bgm.emplace_back(0, sample);
    }
    song.keys[0][0] = {sample};
    Engine engine(song);
    float out[2];
    engine.mix(out, 0);
    EXPECT_TRUE(engine.overloaded);
    EXPECT_NEAR(out[0], .256, .00001);
    engine.mix(out, 21);
    EXPECT_NEAR(out[0], .256, .00001);
    std::jthread callback([&](std::stop_token stop) {
        float buffer[64];
        while (!stop.stop_requested()) {
            engine.mix(buffer, 10000);
        }
    });
    for (int i = 0; i < 100; i++) {
        engine.retry();
        while (!engine.active()) {
            std::this_thread::yield();
        }
        for (int j = 0; j < 300; j++) {
            engine.edge(0, false, 10000 + j, 0);
        }
    }
}

TEST(Audio, ValidateSlices) {
    auto chart = bms::load(BMSON_FIXTURE, 0, true);
    chart.timed.resize(1);
    chart.wav[1] = "seven.bmson";
    auto &event = chart.timed.front();
    event.durationUs = -1;
    try {
        auto song = prepare(chart, std::filesystem::path(BMSON_FIXTURE).parent_path());
        FAIL();
    } catch (const std::runtime_error &error) {
        EXPECT_NE(std::string(error.what()).find("invalid slice"), std::string::npos);
    }
}

TEST(Audio, ResampleAndSlice) {
    char path[] = "/tmp/septone-audio-XXXXXX";
    ASSERT_NE(mkdtemp(path), nullptr);

    struct Cleanup {
        std::filesystem::path dir;

        ~Cleanup() {
            std::error_code ec;
            std::filesystem::remove_all(dir, ec);
        }
    } temp{path};

    auto c = bms::parse("#BPM 120\n#WAV01 key.wav\n#00019:01", 0, true);
    for (int rate : {44100, 96000}) {
        SF_INFO info{};
        info.samplerate = rate;
        info.channels = 1;
        info.format = SF_FORMAT_WAV | SF_FORMAT_FLOAT;
        std::unique_ptr<SNDFILE, decltype(&sf_close)> f(
            sf_open((temp.dir / "key.wav").c_str(), SFM_WRITE, &info), sf_close);
        ASSERT_TRUE(f);
        float values[] = {0, .5, 1};
        ASSERT_EQ(sf_writef_float(f.get(), values, 3), 3);
        f.reset();
        auto s = prepare(c, temp.dir);
        auto clip = s.keys[6].at(0).front();
        ASSERT_EQ(clip.size(), rate == 44100 ? 8 : 4);
        EXPECT_FLOAT_EQ(clip[2], rate == 44100 ? .459375f : 1.f);
        EXPECT_EQ(clip.back(), 1);
    }
    auto layered = bms::parseBmson(R"({"version":"1.0.0","info":{"init_bpm":120},
     "sound_channels":[{"name":"missing.wav","notes":[{"x":7,"y":0}]},
                       {"name":"key.wav","notes":[{"x":7,"y":0}]}]})");
    auto layers = prepare(layered, temp.dir);
    ASSERT_EQ(layers.warnings.size(), 1);
    ASSERT_EQ(layers.keys[6].at(0).size(), 1);
    EXPECT_EQ(layers.keys[6].at(0)[0].back(), 1);
    auto continued = bms::parseBmson(R"({"version":"1.0.0","info":{"init_bpm":120},
     "sound_channels":[{"name":"key.wav","notes":[{"x":7,"y":0},
       {"x":7,"y":240,"c":true},{"x":7,"y":480,"c":true},
       {"x":0,"y":720,"c":true},{"x":7,"y":960,"c":true}]},
       {"name":"key.wav","notes":[{"x":7,"y":480}]}]})");
    auto tail = prepare(continued, temp.dir);
    EXPECT_TRUE(tail.keys[6].at(500000).empty());
    EXPECT_EQ(tail.keys[6].at(1000000).size(), 1);
    EXPECT_TRUE(tail.bgm.empty());
    EXPECT_TRUE(tail.keys[6].at(2000000).empty());
    auto &slice = continued.timed.at(1);
    slice.offsetUs = 21;
    EXPECT_EQ(prepare(continued, temp.dir).keys[6].at(500000).at(0).size(), 2);
    slice.offsetUs = 42;
    ASSERT_EQ(frame(42), 2);
    EXPECT_TRUE(prepare(continued, temp.dir).keys[6].at(500000).empty());
    slice.offsetUs = 63;
    EXPECT_TRUE(prepare(continued, temp.dir).keys[6].at(500000).empty());
    slice.durationUs = -1;
    EXPECT_THROW(prepare(continued, temp.dir), std::runtime_error);
    auto mixed = bms::parse("#BPM 120\n#WAV01 Samples/KEY.ogg\n#00019:0102", 0, true);
    auto samples = temp.dir / "samples";
    std::filesystem::create_directory(samples);
    std::filesystem::copy_file(temp.dir / "key.wav", samples / "Key.WAV");
    auto song = prepare(mixed, temp.dir);
    ASSERT_EQ(song.keys[6].at(0).size(), 1);
    EXPECT_TRUE(song.keys[6].at(1000000).empty());
    std::filesystem::copy_file(temp.dir / "key.wav", samples / "key.wav");
    EXPECT_THROW(prepare(mixed, temp.dir), std::runtime_error);
    mixed.wav[1] = "samples/key.wav";
    EXPECT_NO_THROW(prepare(mixed, temp.dir));
    c.timed.front().offsetUs = 1000000;
    EXPECT_THROW(prepare(c, temp.dir), std::runtime_error);
}

TEST(Audio, SilentPositionsAndWarnings) {
    auto chart = bms::parse("#BPM 120\n#00019:0101\n#00001:0202", 0, true);
    auto song = prepare(chart, ".");
    EXPECT_EQ(song.warnings.size(), 2);
    EXPECT_TRUE(song.bgm.empty());
    ASSERT_EQ(song.keys[6].size(), 2);
    float sample[] = {.25, .25};
    song.keys[6][0] = {sample};
    Engine engine(song);
    float out[2];
    engine.mix(out, 0);
    engine.edge(6, false, 1000000, -50000);
    for (int i = 1; i <= 45600; i++) {
        engine.mix(out, i * 1000000LL / 48000);
    }
    EXPECT_EQ(out[0], 0);
}

TEST(Audio, PreallocatedVoices) {
    Song s;
    float sample[] = {.001, .001, .001, .001, .001, .001};
    for (int i = 0; i < 513; i++) {
        s.bgm.emplace_back(i / 256, sample);
    }
    Engine engine(s);
    float out[2];
    engine.mix(out, 0);
    EXPECT_FALSE(engine.overloaded);
    engine.mix(out, 21);
    EXPECT_FALSE(engine.overloaded);
    EXPECT_NEAR(out[0], .512, .00001);
    engine.mix(out, 42);
    EXPECT_TRUE(engine.overloaded);
}

TEST(SceneSounds, InterruptAndRetry) {
    Sounds s;
    using enum Sound;
    s.pcm[Select] = {.5, .5};
    s.pcm[Scratch] = {.25, .25};
    s.pcm[Decide] = {1, 1};
    s.pcm[Clear] = {.125, .125};
    s.pcm[Fail] = {-.125, -.125};
    s.loopResult = true;
    std::array<float, 4> b;
    auto check = [&](float first, float second) {
        s.mix(b, 0);
        EXPECT_EQ(b, (std::array{first, first, second, second}));
    };
    s.play(Select);
    s.play(Scratch);
    check(.375, .25);
    s.master = 50;
    check(.125, .125);
    s.master = 100;
    for (int i = 0; i < 500; i++) {
        s.play(Scratch);
    }
    s.play(Silence);
    s.play(Decide);
    check(.5, 0);
    s.play(Clear);
    s.play(Close);
    check(.0625, .0625);
    s.pcm[Close] = {1, 1};
    s.play(Close);
    check(.5, 0);
    for (auto cue : {Fail, Clear}) {
        s.play(cue);
        check(cue == Fail ? -.0625 : .0625, cue == Fail ? -.0625 : .0625);
        s.play(Close);
        s.play(Silence);
        check(0, 0);
    }
}

TEST(SceneSounds, BankAndConcurrentBursts) {
    namespace fs = std::filesystem;
    char name[] = "/tmp/septone-bank-XXXXXX";
    ASSERT_NE(mkdtemp(name), nullptr);

    struct Cleanup {
        fs::path dir;

        ~Cleanup() {
            std::error_code ec;
            fs::remove_all(dir, ec);
        }
    } temp{name};

    auto set = temp.dir / "Luxe_Flat/sound/nested";
    auto music = temp.dir / "Luxe_Flat/bgm";
    fs::create_directories(set);
    fs::create_directories(music);
    SF_INFO info{};
    info.samplerate = 48000;
    info.channels = 1;
    info.format = SF_FORMAT_WAV | SF_FORMAT_FLOAT;
    for (const auto &path :
         {music / "select.wav", set / "clear.wav", set / "scratch.wav", set / "playstop.wav"}) {
        std::unique_ptr<SNDFILE, decltype(&sf_close)> file(sf_open(path.c_str(), SFM_WRITE, &info),
                                                           sf_close);
        ASSERT_TRUE(file);
        float samples[] = {1, .5};
        ASSERT_EQ(sf_writef_float(file.get(), samples, 2), 2);
    }
    std::ofstream(set / "resultclose.wav") << "invalid";
    Sounds s;
    std::mt19937 rng(66);
    ASSERT_TRUE(s.load(temp.dir, rng));
    ASSERT_TRUE(s.pcm[Close].empty());
    s.play(Clear);
    s.play(Close);
    std::array<float, 6> block;
    s.mix(block, 0);
    EXPECT_EQ(block, (std::array<float, 6>{.5, .5, .25, .25, 0, 0}));
    s.play(Select);
    for (int i = 0; i < 500; i++) {
        s.play(Scratch);
    }
    s.mix(block, 0);
    EXPECT_EQ(block, (std::array<float, 6>{limitSample(16.5f), limitSample(16.5f),
                                           limitSample(8.25f), limitSample(8.25f), .5, .5}));
    {
        std::jthread worker([&](std::stop_token token) {
            while (!token.stop_requested()) {
                s.mix(block, 0);
            }
        });
        for (int i = 0; i < 10000; i++) {
            s.play(Scratch);
            s.play(i % 2 ? Select : Silence);
            s.master = i % 101;
        }
    }
    s.play(Silence);
    s.mix(block, 0);
    EXPECT_EQ(block, (std::array<float, 6>{}));
    s.master = 100;
    s.play(Stop);
    ASSERT_TRUE(s.load(temp.dir, rng));
    s.play(Select);
    s.mix(block, 0);
    EXPECT_EQ(block[0], .5);
    fs::remove(set / "clear.wav");
    ASSERT_TRUE(s.load(temp.dir, rng));
    EXPECT_TRUE(s.pcm[Scratch].empty());
}

TEST(SceneSounds, StopSpansLiveBankReplacement) {
    for (bool started : {false, true}) {
        Sounds s, next;
        s.pcm[Stop] = {1, 1, .5, .5, .25, .25};
        next.pcm[Stop] = {-1, -1};
        next.pcm[Select] = {.125, .125};
        std::array<float, 2> block;
        s.play(Stop);
        if (started) {
            s.mix(block, 0);
            EXPECT_EQ(block.front(), .5);
        }
        s.replace(next, true);
        s.play(Select);
        for (float expected : {1.f, .5f, .25f, 0.f}) {
            if (started && expected == 1) {
                continue;
            }

            s.mix(block, 0);
            EXPECT_EQ(block.front(), .5 * (expected + .125));
        }
        s.play(Stop);
        s.mix(block, 0);
        EXPECT_EQ(block.front(), -.4375);
    }
}

TEST(Audio, AutoplayRateAndOverflow) {
    std::array<float, 8> clip{.25f, 0, .5f, 0, .75f, 0, 1, 0};
    Song song;
    song.bgm.emplace_back(1, clip);
    for (auto [held, step] : {std::pair{1u, 1}, {2u, 2}, {0u, 4}, {4u, 8}, {8u, 12}}) {
        Engine engine(song, true);
        engine.speed(held);
        std::array<float, 48> out{};
        engine.mix(out, 0);
        int first = (4 + step - 1) / step;
        for (int i = 0; i < 24; ++i) {
            int index = (i - first) * step / 4;
            EXPECT_EQ(out[2 * i], i < first || index >= 4 ? 0.f
                                  : index == 3            ? .95f
                                                          : clip[2 * index]);
        }
    }
    Engine changing(song, true);
    std::array<float, 96> block{};
    int64_t expected = 0;
    for (int i = 0; i < 3000; i++) {
        changing.speed(i % 2 ? 8 : 1);
        changing.mix(block, 1000 * i);
        EXPECT_EQ(changing.songTime(1000 * i), expected);
        expected += i % 2 ? 3000 : 250;
    }
    EXPECT_FALSE(changing.overloaded);
    changing.retry();
    changing.mix(block, 4000000);
    EXPECT_EQ(changing.songTime(4001000), 1000);
    Song burst;
    burst.bgm.resize(257, {0, clip});
    Engine full(burst, true);
    full.speed(8);
    full.mix(block, 0);
    EXPECT_TRUE(full.overloaded);
    full.mix(block, 1000);
    EXPECT_EQ(block[0], .25f);
}

TEST(Audio, PcmBudget) {
    constexpr auto frames = PcmBudget::mib / (2 * sizeof(float));
    auto plenty = []() { return UINT64_MAX; };
    auto none = []() -> uint64_t { return 0; };
    PcmBudget text(1024);
    text.charge(1024 * frames, none);
    EXPECT_THROW(text.charge(1, plenty), PcmError);
    PcmBudget system(256);
    system.charge(256 * frames, none);
    EXPECT_THROW(system.charge(1, plenty), PcmError);

    PcmBudget pulse(2560);
    EXPECT_THROW(pulse.charge(UINT64_MAX, plenty), PcmError);
    EXPECT_THROW(pulse.charge(1024 * frames + 1, plenty), PcmError);
    pulse.charge(1024 * frames, none);
    EXPECT_THROW(pulse.charge(1, none), PcmError);
    EXPECT_THROW(
        pulse.charge(1023 * frames, []() -> uint64_t { return 2111 * PcmBudget::mib - 1; }),
        PcmError);
    pulse.charge(1023 * frames, []() -> uint64_t { return 2111 * PcmBudget::mib; });
    pulse.charge(frames, plenty);
    pulse.charge(157 * frames, plenty);
    pulse.charge(355 * frames, plenty);
    EXPECT_THROW(pulse.charge(1, plenty), PcmError);
}

TEST(Audio, MemoryHeadroom) {
    char path[] = "/tmp/septone-memory-XXXXXX";
    ASSERT_NE(mkdtemp(path), nullptr);
    namespace fs = std::filesystem;
    fs::path proc = path, groups = proc / "groups", leaf = groups / "parent/child";
    fs::create_directories(proc / "self");
    auto available = [&] { return availableMemory(proc, groups); };
    EXPECT_EQ(available(), 0);
    std::ofstream(proc / "meminfo") << "MemAvailable: -2 kB\n";
    EXPECT_EQ(available(), 0);
    std::ofstream(proc / "meminfo") << "MemTotal: 1000 kB\nMemAvailable: 500 kB\n";
    std::ofstream(proc / "self/cgroup") << "0::/parent/child\n";
    EXPECT_EQ(available(), 512000);
    fs::create_directories(leaf);
    std::ofstream(leaf / "memory.max") << "max\n";
    EXPECT_EQ(available(), 512000);
    std::ofstream(leaf.parent_path() / "memory.max") << "400000\n";
    EXPECT_EQ(available(), 0);
    std::ofstream(leaf.parent_path() / "memory.current") << "30000\n";
    EXPECT_EQ(available(), 370000);
    std::ofstream(leaf / "memory.max") << "600000\n";
    std::ofstream(leaf / "memory.current") << "500000\n";
    EXPECT_EQ(available(), 100000);
    std::ofstream(leaf / "memory.current") << "600001\n";
    EXPECT_EQ(available(), 0);
    std::ofstream(leaf / "memory.current") << "unknown\n";
    EXPECT_EQ(available(), 0);
    fs::remove_all(proc);
}

TEST(Audio, OutputHealth) {
    EXPECT_EQ(health(false, 0, 100, 5100), Health::Starting);
    EXPECT_EQ(health(false, 0, 100, 5101), Health::Stalled);
    EXPECT_EQ(health(false, 100, 50, 600), Health::Live);
    EXPECT_EQ(health(false, 100, 50, 601), Health::Waiting);
    EXPECT_EQ(health(false, 100, 50, 5101), Health::Stalled);
    EXPECT_EQ(health(true, 5100, 50, 5101), Health::Failed);
    EXPECT_EQ(health(false, 5101, 50, 5101), Health::Live);
}

TEST(Audio, RenegotiationPreservesProgress) {
    OutputSnapshot current{48000, 48000, 128, 9990, 2667};
    current.resetFormat();
    EXPECT_EQ(current.rate, 0u);
    EXPECT_EQ(current.graph, 0u);
    EXPECT_EQ(current.quantum, 0u);
    EXPECT_EQ(current.delayUs, 0);
    EXPECT_EQ(current.state(false, 0, 10001), Health::Waiting);
    EXPECT_EQ(current.state(false, 0, 14991), Health::Stalled);
}
