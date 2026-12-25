#include "preview_worker.hpp"
#include "sounds.hpp"
#include <chrono>
#include <fstream>
#include <gtest/gtest.h>
#include <sndfile.h>

namespace {
using namespace audio;
namespace fs = std::filesystem;

TEST(Audition, CursorDebouncesOnlyStarts) {
    PreviewCursor cursor;
    EXPECT_TRUE(cursor.change("a", "1", 0));
    EXPECT_FALSE(cursor.start(349));
    EXPECT_TRUE(cursor.change("b", "2", 349));
    EXPECT_TRUE(cursor.change("a", "1", 350));
    EXPECT_FALSE(cursor.start(699));
    EXPECT_TRUE(cursor.start(700));
    EXPECT_FALSE(cursor.start(701));
    EXPECT_FALSE(cursor.change("a", "1", 702));
    EXPECT_TRUE(cursor.change("a", "3", 703));
    EXPECT_TRUE(cursor.change({}, {}, 704));
    EXPECT_FALSE(cursor.start(5000));
    EXPECT_TRUE(cursor.change("a", "1", 5000));
    EXPECT_TRUE(cursor.start(5350));
}

TEST(Audition, IndependentStemsAndResume) {
    Sounds scene;
    scene.pcm[Select] = {.5f, .5f};
    scene.audition = {{.25f, .25f, .25f, .25f}, {.5f, .5f, .5f, .5f}};
    scene.play(Select);
    scene.master = 50;
    scene.keys = 0;
    std::array<float, 2> block;
    scene.mix(block, 0);
    EXPECT_EQ(block[0], .125f);
    scene.keys = 100;
    scene.music = 0;
    scene.mix(block, 0);
    EXPECT_EQ(block[0], .25f);
    scene.music = 100;
    scene.effectsLevel = 0;
    scene.pcm[Scratch] = {1, 1};
    scene.play(Scratch);
    scene.mix(block, 0);
    EXPECT_EQ(block[0], .125f);
}

TEST(Audition, NormalizeAndRetry) {
    Song song;
    std::array<float, 2> pcm{.5f, .5f};
    song.bgm.emplace_back(0, pcm);
    EXPECT_FLOAT_EQ(chartGain(song), .2f);
    pcm.fill(.05f);
    EXPECT_FLOAT_EQ(chartGain(song), 2.f);
    pcm.fill(0);
    EXPECT_FLOAT_EQ(chartGain(song), 1.f);
    pcm.fill(.25f);
    song.bgm.emplace_back(1, pcm, true);
    song.musicGain = 0;
    song.keyGain = .5f;
    Engine engine(song, true);
    for (int i = 0; i < 2; i++) {
        std::array<float, 4> block;
        engine.mix(block, i * 1000);
        EXPECT_EQ(block[0], 0);
        EXPECT_EQ(block[2], .125f);
        engine.retry();
    }
}

class PreviewFiles : public testing::Test {
protected:
    fs::path dir;

    void SetUp() override {
        char temp[] = "/tmp/audition-XXXXXX";
        ASSERT_NE(mkdtemp(temp), nullptr);
        dir = temp;
    }

    void TearDown() override {
        fs::remove_all(dir);
    }

    void write(const char *name, float value) {
        SF_INFO info{.samplerate = 48000, .channels = 1, .format = SF_FORMAT_WAV | SF_FORMAT_FLOAT};
        std::unique_ptr<SNDFILE, decltype(&sf_close)> file(
            sf_open((dir / name).c_str(), SFM_WRITE, &info), sf_close);
        ASSERT_TRUE(file);
        ASSERT_EQ(sf_writef_float(file.get(), &value, 1), 1);
    }
};

TEST_F(PreviewFiles, BmsonAndFullSongCancellation) {
    auto path = dir / "song.bmson";
    std::ofstream(path) << R"({"version":"1.0.0",
"info":{"preview_music":"demo.wav","resolution":240,"init_bpm":120},
"sound_channels":[{"name":"bad.wav","notes":[{"x":0,"y":0}]},
{"name":"key.wav","notes":[{"x":7,"y":0},{"x":7,"y":9600}]}]})";
    write("demo.wav", .5f);
    write("key.wav", .25f);
    EXPECT_EQ(previewSong(path, {}).music, std::vector<float>(2, .5f));
    fs::remove(dir / "demo.wav");
    std::ofstream(dir / "bad.wav") << "bad";
    EXPECT_EQ(previewSong(path, {}).keys, std::vector<float>(2, .25f));
    fs::remove(dir / "bad.wav");
    auto chart = bms::load(path, 0, true);
    std::stop_source stop;
    auto full = prepare(chart, dir, stop.get_token());
    EXPECT_EQ(full.keys[6].size(), 2u);
    stop.request_stop();
    EXPECT_THROW(prepare(chart, dir, stop.get_token()), std::runtime_error);
}

TEST_F(PreviewFiles, PriorityMalformedFallbackAndCancellation) {
    auto chart = dir / "song.bms";
    std::ofstream(chart)
        << "#BPM 120\n#PREVIEW special.wav\n#WAV01 key.wav\n#00019:01\n#00001:01\n";
    std::stop_source stop;
    auto read = [&] { return previewSong(chart, stop.get_token()); };
    EXPECT_TRUE(read().music.empty());
    write("key.wav", .25f);
    write("PREVIEW.WAV", .5f);
    write("special.wav", .75f);
    EXPECT_EQ(read().music, std::vector<float>(2, .75f));
    std::ofstream(dir / "special.wav") << "bad";
    EXPECT_EQ(read().music, std::vector<float>(2, .5f));
    fs::remove(dir / "PREVIEW.WAV");
    auto result = read();
    EXPECT_EQ(result.music, std::vector<float>(2, .25f));
    EXPECT_EQ(result.keys, result.music);
    PreviewWorker worker;
    for (int i = 0; i < 100; ++i) {
        worker.request(chart);
        worker.request({});
        EXPECT_FALSE(worker.take());
    }
    worker.request(chart);
    std::optional<Audition> last;
    for (int i = 0; i < 200 && !last; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        last = worker.take();
    }
    ASSERT_TRUE(last);
    EXPECT_EQ(last->keys, result.keys);
}
}
