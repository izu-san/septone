#include "selection.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
class JudgeLayoutTest : public testing::Test {
protected:
    std::filesystem::path root = std::filesystem::temp_directory_path() / "judge-XXXXXX";

    void SetUp() override {
        auto path = root.string();
        ASSERT_NE(mkdtemp(path.data()), nullptr);
        root = path;
    }

    void TearDown() override {
        std::filesystem::remove_all(root);
    }

    std::filesystem::path writeSkin(std::string_view script) const {
        auto path = root / "play7ac.luaskin";
        std::ofstream(root / "sheet.png") << "geometry only";
        std::ofstream(path) << script;
        return path;
    }

    std::filesystem::path skin(std::string_view extra) const {
        return writeSkin(std::string(R"(
local images={}
local image={id="hit",dst={{x=100,y=20,w=50,h=20}}}
local number={id="count",dst={{x=5,y=2,w=10,h=12}}}
local value={id="count",src=1,w=100,h=12,divx=10,digit=4,space=2}
local group={id="feedback",shift=true,images={image},numbers={number}}
)") + std::string(extra) +
                         R"(
return {w=1920,h=1080,source={{id=1,path="sheet.png"}},
 image=images,value={value},
 judge={group},destination={{id="feedback"}}}
)");
    }

    std::filesystem::path gauge(int types, bool pulse = true) const {
        return writeSkin("local types=" + std::to_string(types) + "\n" +
                         (pulse ? "local range=nil" : "local range=0") + R"(
local nodes,images={},{}
for i=1,types*6 do
    nodes[i]="cell"..i
    images[i]={id=nodes[i],src=1,x=(i-1)*8,y=0,w=8,h=4}
end
return {w=1920,h=1080,source={{id=1,path="sheet.png"}},image=images,
    gauge={id="meter",parts=5,range=range,nodes=nodes},
    destination={{id="meter",dst={{x=20,y=10,w=100,h=4}}}}}
)");
    }
};

TEST_F(JudgeLayoutTest, RejectsMalformedLayoutsBeforeSampling) {
    for (std::string slot : {"images[2]", "numbers[6]"}) {
        auto path = skin("group." + slot + "={id='bad',dst={{time=-1}}}");
        try {
            Selection scene(path);
            FAIL() << "Loaded invalid " << slot;
        } catch (const std::runtime_error &error) {
            std::string_view reason = error.what();
            EXPECT_TRUE(reason.contains("play7ac.luaskin: judge feedback." + slot)) << reason;
            EXPECT_TRUE(reason.contains("invalid frame time")) << reason;
        }
    }
    EXPECT_THROW(Selection{skin("number.dst=nil")}, std::runtime_error);
    EXPECT_THROW(Selection{skin("number.offsetcenter='bad'")}, std::runtime_error);
}

TEST_F(JudgeLayoutTest, RejectsInvalidComboFieldsAtLoad) {
    for (auto field : {"digit=0", "digit=nil", "space='2'", "padding='1'", "zeropadding='1'"}) {
        SCOPED_TRACE(field);
        EXPECT_THROW(Selection{skin(std::string("group.numbers={[6]=number} value.") + field)},
                     std::runtime_error);
    }
}

TEST_F(JudgeLayoutTest, PreparedFramesSurviveSourceChangesAndMissingSlots) {
    Selection scene(skin(R"(
group.images[2]=false
group.numbers={false,false}
image.draw=function() image.dst[1].time=-1 return true end
)"));
    for (int grade : {0, 1, 0}) {
        scene.sample({.combo = 1, .grade = grade});
        EXPECT_EQ(scene.items().size(), grade == 0 ? 1u : 0u);
    }
}

TEST_F(JudgeLayoutTest, ComboAlignmentAndShiftAreFrameLocal) {
    Selection scene(skin(""));
    for (int combo : {1, 12, 0, 1}) {
        scene.sample({.combo = combo, .grade = 0});
        const auto &items = scene.items();
        const int digits = combo == 0 ? 0 : combo == 1 ? 1 : 2;
        ASSERT_EQ(items.size(), digits + 1u);
        EXPECT_EQ(items.back().x, 100 - 6 * digits);
        for (int i = 0; i < digits; ++i) {
            EXPECT_EQ(items[i].x, 85 + (4 - digits) * 6 + i * 12);
            EXPECT_EQ(items[i].y, 22);
        }
    }
}

TEST_F(JudgeLayoutTest, GradeSelectsImageAndComboDigitsWithoutShift) {
    Selection scene(skin(R"(
group.shift=false
for i=1,6 do
    images[i]={id="grade"..i,src=1,x=50*(i-1),y=12,w=50,h=20}
    group.images[i]={id=images[i].id,dst=image.dst}
    group.numbers[i]={id="count",dst={{x=5,y=i,w=10,h=12}}}
end
)"));
    for (int grade = 0; grade < 6; ++grade) {
        SCOPED_TRACE(grade);
        scene.sample({.combo = 42, .grade = grade});
        const auto &items = scene.items();
        ASSERT_EQ(items.size(), grade < 3 ? 3u : 1u);
        EXPECT_EQ(items.back().x, 100);
        EXPECT_EQ(items.back().sx, 50 * grade);
        EXPECT_EQ(items.back().sy, 12);
        if (grade < 3) {
            EXPECT_EQ(items[0].x, 97);
            EXPECT_EQ(items[1].x, 109);
            EXPECT_EQ(items[0].y, 21 + grade);
            EXPECT_EQ(items[1].y, 21 + grade);
            EXPECT_EQ(items[0].sx, 40);
            EXPECT_EQ(items[1].sx, 20);
        }
    }
}

TEST_F(JudgeLayoutTest, GaugePulseHoldsUntilNextCycle) {
    Selection scene(gauge(6), {}, {}, {.deferFirstSample = true, .decorationSeed = 0});
    auto check = [&](int us, std::string_view cells) {
        scene.sample({.us = us, .play = 0, .gaugeType = 3, .gauge = 100});
        const auto &parts = scene.items();
        ASSERT_EQ(parts.size(), 5u);
        for (int i = 0; i < 5; ++i) {
            EXPECT_EQ(parts[i].sx, 8 * (18 + cells[i] - '0'));
        }
    };
    // Seed zero gives pulses of two and zero with the default range.
    check(1000, "00224");
    check(34000, "00224");
    check(35000, "00004");
}

TEST_F(JudgeLayoutTest, GaugeSelectsFillThresholdAndCourseNodes) {
    for (int types : {6, 9}) {
        Selection scene(gauge(types, false));
        // Zero-based offsets in each six-cell strip: high/low pairs for on, off and tip.
        for (int type = 0; type < 9; ++type) {
            SCOPED_TRACE(type);
            const int strip = type < types ? type : type - 3;
            auto check = [&](float level, std::string_view easy, std::string_view normal,
                             std::string_view hard) {
                SCOPED_TRACE(level);
                scene.sample({.us = 100000, .play = 0, .gaugeType = type, .gauge = level});
                const auto &parts = scene.items();
                ASSERT_EQ(parts.size(), 5u);
                const auto cells = type == 0 ? easy : type < 3 ? normal : hard;
                for (int i = 0; i < 5; ++i) {
                    EXPECT_EQ(parts[i].x, 20 + 20 * i);
                    EXPECT_EQ(parts[i].w, 20);
                    EXPECT_EQ(parts[i].sx, 8 * (strip * 6 + cells[i] - '0'));
                }
            };
            check(0, "33222", "33322", "22222");
            check(1, "53222", "53322", "42222");
            check(59.9f, "15222", "15322", "04222");
            check(60, "11422", "11522", "00422");
            check(80, "11042", "11142", "00042");
            check(100, "11004", "11104", "00004");
        }
    }
}
} // namespace
