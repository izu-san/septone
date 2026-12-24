#include "chart.hpp"
#include <algorithm>
#include <gtest/gtest.h>

using namespace bms;

TEST(Chart, KeysScratchAndHolds) {
    const auto c = parse(R"(#PLAYER 1
#wav0a key sound.wav
#WAV0B tail.ogg
#LNOBJ ZZ
#00251:000B
#00151:0A00
#00112:0a00
#00112:00zz
#00113:01
#00114:02
#00115:03
#00118:04
#00119:05
#00116:06
)",
                         0);
    ASSERT_EQ(c.notes.size(), 8u);
    for (int i = 0; i < 8; ++i) {
        EXPECT_EQ(c.notes[i].lane, i);
    }
    EXPECT_EQ(c.wav.at(10), "key sound.wav");
    EXPECT_EQ(c.notes[0].sound, 10);
    EXPECT_EQ(c.notes[0].release, 11);
    EXPECT_EQ(c.notes[0].end, (Position{2, 1, 2}));
    EXPECT_EQ(c.notes[1].end, (Position{1, 1, 2}));
    EXPECT_EQ(c.notes[1].release, 0);
    EXPECT_FALSE(c.notes[7].end);
    EXPECT_EQ(c.notes[7].sound, 6);
    const auto mirror = layout(Mode::Mirror, 0);
    EXPECT_EQ(mirror, (Mapping{6, 5, 4, 3, 2, 1, 0, 7}));
    auto moved = place(c, mirror);
    EXPECT_EQ(moved[0].lane, 6);
    EXPECT_EQ(moved[0].end, c.notes[0].end);
    EXPECT_EQ(moved[7], c.notes[7]);
}

TEST(Chart, RetryAndReroll) {
    constexpr auto source = R"(#RANDOM 2
#IF 1
#WAV01 first.wav
#00158:0101
#ELSEIF 2
#WAV01 second.wav
#00119:01
#ENDIF
#ENDRANDOM
#00116:01
)";
    const auto c = parse(source, 5489);
    EXPECT_EQ(c.choices, (std::vector<uint32_t>{1}));
    EXPECT_EQ(c.wav.at(1), "first.wav");
    EXPECT_EQ(parse(source, 1).wav.at(1), "second.wav");
    ASSERT_EQ(c.notes.size(), 2u);
    EXPECT_TRUE(c.notes[0].end);
    EXPECT_EQ(c.notes[0].release, 0);
    const Mapping normal{0, 1, 2, 3, 4, 5, 6, 7};
    EXPECT_EQ(layout(Mode::Normal, 22), normal);
    const auto saved = layout(Mode::Random, 5489);
    EXPECT_EQ(saved, (Mapping{5, 0, 2, 1, 3, 6, 4, 7}));
    const auto retry = place(c, saved);
    for (uint32_t seed = 0; seed < 128; ++seed) {
        auto m = layout(Mode::Random, seed);
        EXPECT_EQ(m, layout(Mode::Random, seed));
        EXPECT_EQ(m[7], 7);
        auto notes = place(c, m);
        for (auto &note : notes) {
            note.lane = std::find(m.begin(), m.end(), note.lane) - m.begin();
        }
        EXPECT_EQ(notes, c.notes);
        std::ranges::sort(m);
        EXPECT_EQ(m, normal);
    }
    EXPECT_EQ(place(c, saved), retry);
    EXPECT_EQ(c, parse(source, 5489));
}

TEST(Chart, NestedBranches) {
    auto c = parse("#RANDOM 1\n#IF 2\n#RANDOM 4\n#ENDRANDOM\n#ELSE\n#RANDOM 2\n#IF "
                   "1\n#00118:01\n#ELSE\n#00119:02\n#ENDIF\n#ENDRANDOM\n#ENDIF",
                   5489);
    EXPECT_EQ(c.choices, (std::vector<uint32_t>{1, 1}));
    EXPECT_THROW(parse("#RANDOM 2\n#IF 2\n#00119:01\n#ENDIF\n#00111:01", 5489), std::runtime_error);
}

TEST(Chart, RejectMalformed) {
    for (auto bad :
         {"#PLAYER 4", "#BASE 16", "#00121:01", "#00111:A", "#00111:!-", "#00151:01", "#LNTYPE 2",
          "#00111:01\n#00111:0100", "#00111:0001\n#00151:01000100", "#LNOBJ ZZ\n#00111:ZZ",
          "#LNOBJ ZZ\n#00151:0101\n#00211:ZZ", "#IF 1", "#SWITCH 1", "#SETRANDOM 2", "#RANDOM 0",
          "#RANDOM 4294967296", "#RANDOM 1\n#IF 1", "#ENDRANDOM", "#ENDIF"}) {
        SCOPED_TRACE(bad);
        EXPECT_THROW(parse(std::string("#00019:01\n") + bad, 0), std::runtime_error);
    }
}

TEST(Chart, ControlBoundaries) {
    std::string source;
    for (int n = 0; n < 300; ++n) {
        source += "#RANDOM 1\n#IF 1\n#ENDIF\n";
    }
    auto c = parse(source + "#RANDOM 4294967295\n#00119:01", 0);
    EXPECT_EQ(c.choices.size(), 301u);
    EXPECT_THROW(parse("#RANDOM 1\n#IF 1\n#RANDOM 1\n#ENDIF\n#00119:01", 0), std::runtime_error);
    EXPECT_THROW(parse("#00159:0101\n#00119:0002", 0), std::runtime_error);
    EXPECT_THROW(place(c, Mapping{}), std::invalid_argument);
}

TEST(Chart, ObjectLimit) {
    std::string text = "#00159:";
    text.append(2000000, '1');
    EXPECT_EQ(parse(text, 0).notes.size(), 500000u);
    text += "11";
    EXPECT_THROW(parse(text, 0), std::runtime_error);
}

TEST(Chart, LegacySinglePlayer) {
    std::string source = "#PLAYER 3\n#00121:00\n#00119:01";
    source.push_back('\0');
    EXPECT_TRUE(parse(source, 0).playerWarning);
    EXPECT_TRUE(parse("#PLAYER 0\n#00118:01", 0).playerWarning);
    EXPECT_THROW(parse(source + "#00111:01", 0), std::runtime_error);
    EXPECT_THROW(parse("#00119:01\n#001e1:01", 0), std::runtime_error);
    EXPECT_THROW(parse("#00119:01\n#00141:01", 0), std::runtime_error);
}

TEST(Chart, DirectiveBoundaries) {
    EXPECT_TRUE(parse("#PLAYER 00\n#00119:01", 0).playerWarning);
    std::string nested;
    for (int i = 0; i < 256; ++i) {
        nested += "#RANDOM 1\n#IF 1\n";
    }
    nested += "#00119:01\n";
    for (int i = 0; i < 256; ++i) {
        nested += "#ENDIF\n#ENDRANDOM\n";
    }
    EXPECT_EQ(parse(nested, 0).choices.size(), 256u);
    auto deeper = "#RANDOM 1\n#IF 1\n" + nested + "#ENDIF\n#ENDRANDOM\n";
    try {
        parse(deeper, 0);
        FAIL() << "Accepted 257 nested conditions";
    } catch (const std::runtime_error &error) {
        EXPECT_NE(std::string_view(error.what()).find("too deep"), std::string_view::npos);
    }
    EXPECT_THROW(parse("#LNOBJ ZZ\n#00119:01ZZZZ", 0), std::runtime_error);
    EXPECT_THROW(parse("#RANDOM 1\n#IF 2\n#SWITCH 1\n#ENDIF\n#00119:01", 0), std::runtime_error);
    EXPECT_EQ(parse("#RANDOM 1\n#IF 1\n#RANDOM 1\n#RANDOM "
                    "1\n#ENDRANDOM\n#ENDIF\n#00119:01",
                    0)
                  .choices.size(),
              3u);
}

TEST(Chart, Base62PreservesCaseAndAssociations) {
    const auto c = parse("#WAVAA upper.wav\n#wAvAa lower.wav\n#WAVaA tail.wav\n#WAVzz last.wav\n"
                         "#LNOBJ zZ\n#00119:AAaA\n#00116:AazZ\n#00158:AaaA\n#00211:zz\n"
                         "#base\t062\r\n",
                         0);
    EXPECT_EQ(c.wav.at(630), "upper.wav");
    EXPECT_EQ(c.wav.at(656), "lower.wav");
    EXPECT_EQ(c.wav.at(2242), "tail.wav");
    EXPECT_EQ(c.wav.at(3843), "last.wav");
    const std::vector<Note> expected{{{1, 0, 1}, 5, 656, Position{1, 1, 2}, 2242},
                                     {{1, 0, 1}, 6, 630, {}},
                                     {{1, 0, 1}, 7, 656, Position{1, 1, 2}},
                                     {{1, 1, 2}, 6, 2242, {}},
                                     {{2, 0, 1}, 0, 3843, {}}};
    EXPECT_EQ(c.notes, expected);
}

TEST(Chart, GlobalRadix) {
    const std::string source = "#WAVAA first\n#WAVaa second\n#00159:AAaa\n";
    for (auto suffix : {"", "#BASE 36", "#BASE 62\n#BASE 36"}) {
        auto c = parse(source + suffix, 0);
        ASSERT_EQ(c.wav.size(), 1u);
        EXPECT_EQ(c.wav.at(370), "second");
        ASSERT_EQ(c.notes.size(), 1u);
        EXPECT_EQ(c.notes.front().release, 0);
    }
    auto c = parse(source + "#RANDOM 1\n#IF 2\n#BASE 62\n#ENDIF", 0);
    EXPECT_EQ(c.wav.size(), 2u);
    ASSERT_EQ(c.notes.size(), 1u);
    EXPECT_EQ(c.notes.front().release, 2268);
    EXPECT_EQ(c.choices, (std::vector<uint32_t>{1}));
}

TEST(Chart, InvalidRadixAndDigits) {
    for (auto base : {"#BASE 36\n", "#BASE 62\n"}) {
        for (auto bad :
             {"#BASE 16", "#BASE", "#BASE +62", "#BASE:62", "#BASE62", "#BASE 62 junk",
              "#WAV!a name", "#WAV1 name", "#LNOBJ 00", "#LNOBJ !A", "#00211:!0", "#00259:0!"}) {
            SCOPED_TRACE(bad);
            try {
                parse(std::string(base) + "#00119:01\n" + bad, 0);
                FAIL() << "accepted invalid data";
            } catch (const std::runtime_error &e) {
                EXPECT_TRUE(std::string_view(e.what()).starts_with("line 3:")) << e.what();
            }
        }
    }
}

TEST(Chart, BaseBpmIsNotARadix) {
    auto chart = parse("#WAVCMD 00 01 02\n#BASEBPM 140\n#WAV0a note.wav\n#00119:0A", 0);
    EXPECT_EQ(chart.wav.at(chart.notes.at(0).sound), "note.wav");
}

TEST(Chart, InvalidPlayableDigits) {
    for (auto row : {"#00111:!0", "#00116:0!", "#00151:!0"}) {
        try {
            parse(std::string("#BASE 62\n#00119:01\n") + row, 0);
            FAIL() << "accepted invalid ID";
        } catch (const std::runtime_error &e) {
            EXPECT_STREQ(e.what(), "line 3: invalid object ID");
        }
    }
}

TEST(Chart, RankAndTotal) {
    auto rules = [](std::string headers) { return parse(headers + "\n#00118:01", 0).rules; };
    auto defaults = rules("");
    EXPECT_FALSE(defaults.rawRank);
    EXPECT_FALSE(defaults.rawTotal);
    EXPECT_EQ(defaults.rank, 75);
    EXPECT_EQ(defaults.total, 260);
    for (int i = 0; i <= 4; ++i) {
        EXPECT_EQ(rules("#RANK " + std::to_string(i)).rank, (i + 1) * 25);
    }
    auto r = rules("\xef\xbb\xbf#rank\t+03 \n#DEFEXRANK 101\n#TOTAL +3.25e2\n"
                   "#RANK 5\n#DEFEXRANK 0\n#TOTAL nan\n#TOTAL -1");
    EXPECT_EQ(r.rawRank, 101);
    EXPECT_EQ(r.kind, RankKind::DefExRank);
    EXPECT_EQ(r.rank, 75);
    EXPECT_EQ(r.rawTotal, 325);
    EXPECT_EQ(r.total, 325);
    EXPECT_EQ(rules("#DEFEXRANK 80\n#RANK 3").rank, 100);
    EXPECT_EQ(rules("#TOTAL 1e-310").rawTotal, 1e-310);
    EXPECT_EQ(rules("#RANK -0").rank, 25);
    EXPECT_EQ(rules("#DEFEXRANK 80").rank, 60);
    EXPECT_EQ(rules("#DEFEXRANK 1").rank, 0);
    EXPECT_FALSE(rules("#DEFEXRANK 1").supported());
    EXPECT_TRUE(rules("#DEFEXRANK 167\n#TOTAL 1000000").supported());
    EXPECT_FALSE(rules("#DEFEXRANK 168").supported());
    EXPECT_FALSE(rules("#TOTAL 1000001").supported());
    EXPECT_THROW(rules("#RANK 3\n#DEFEXRANK 28633116"), std::runtime_error);
    EXPECT_EQ(rules("#DEFEXRANK 28633116\n#RANK 0").rank, 25);
    for (auto bad : {"", "1x", "+-2", "３", "2147483648", "0x3", "1.0f"}) {
        EXPECT_FALSE(rules(std::string("#RANK ") + bad).rawRank);
    }
    for (auto bad : {"0", "1e400", "Inf", "2f", "0x1p4", "3.4x", "1e-500"}) {
        EXPECT_FALSE(rules(std::string("#TOTAL ") + bad).rawTotal);
    }
}

TEST(Chart, BranchRulesAndPlacement) {
    Source s{"#BPM 120\n#RANK 3\n#RANDOM 2\n#IF 1\n#TOTAL 345\n"
             "#ELSE\n#DEFEXRANK 80\n#ENDIF\n#ENDRANDOM\n#00118:01",
             false};
    auto c = s.decode(5489, false);
    EXPECT_EQ(c.rules.rank, 100);
    EXPECT_EQ(c.rules.total, 345);
    EXPECT_EQ(c.rules, s.decode(5489, true).rules);
    auto other = s.decode(1, true);
    EXPECT_EQ(other.rules.rank, 60);
    EXPECT_EQ(other.rules.total, 260);
    auto saved = c.rules;
    for (auto mode : {Mode::Mirror, Mode::Random}) {
        EXPECT_EQ(place(c, layout(mode, 42)).size(), c.notes.size());
        EXPECT_EQ(c.rules, saved);
    }
}

TEST(Chart, OrdinaryHeadCount) {
    std::string text =
        "#00118:" + std::string(998, '1') + "\n#00256:0101\n#00101:01\n#00131:01\n#001D1:01";
    auto chart = parse("#LNMODE 1\n" + text, 0);
    ASSERT_EQ(chart.notes.size(), 500u);
    EXPECT_EQ(chart.rules.total, 330.6521739130435);
    EXPECT_EQ(parse("#LNMODE 3\n#LNMODE 0\n" + text, 0).rules, chart.rules);
    EXPECT_THROW(parse("#LNMODE ２\n" + text, 0), std::runtime_error);
    EXPECT_GT(parse("#LNMODE 2\n" + text, 0).rules.total, chart.rules.total);
}
