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

    std::filesystem::path skin(std::string_view extra) const {
        auto path = root / "play7ac.luaskin";
        std::ofstream(root / "sheet.png") << "geometry only";
        std::ofstream(path) << R"(
local image={id="hit",dst={{x=100,y=20,w=50,h=20}}}
local number={id="count",dst={{x=5,y=2,w=10,h=12}}}
local value={id="count",src=1,w=100,h=12,divx=10,digit=4,space=2}
local group={id="feedback",shift=true,images={image},numbers={number}}
)" << extra << R"(
return {w=1920,h=1080,source={{id=1,path="sheet.png"}},
 value={value},
 judge={group},destination={{id="feedback"}}}
)";
        return path;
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
} // namespace
