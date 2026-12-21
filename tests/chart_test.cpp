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
  for (int i = 0; i < 8; ++i)
    EXPECT_EQ(c.notes[i].lane, i);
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
  EXPECT_EQ(saved, (Mapping{5, 2, 3, 6, 4, 0, 1, 7}));
  const auto retry = place(c, saved);
  for (uint32_t seed = 0; seed < 128; ++seed) {
    auto m = layout(Mode::Random, seed);
    EXPECT_EQ(m, layout(Mode::Random, seed));
    EXPECT_EQ(m[7], 7);
    auto notes = place(c, m);
    for (auto &note : notes)
      note.lane = std::find(m.begin(), m.end(), note.lane) - m.begin();
    EXPECT_EQ(notes, c.notes);
    std::ranges::sort(m);
    EXPECT_EQ(m, normal);
  }
  EXPECT_EQ(place(c, saved), retry);
  EXPECT_EQ(c, parse(source, 5489));
}

TEST(Chart, NestedBranches) {
  auto c =
      parse("#RANDOM 1\n#IF 2\n#RANDOM 4\n#ENDRANDOM\n#ELSE\n#RANDOM 2\n#IF "
            "1\n#00118:01\n#ELSE\n#00119:02\n#ENDIF\n#ENDRANDOM\n#ENDIF",
            5489);
  EXPECT_EQ(c.choices, (std::vector<uint32_t>{1, 1}));
  EXPECT_THROW(parse("#RANDOM 2\n#IF 2\n#00119:01\n#ENDIF\n#00111:01", 5489),
               std::runtime_error);
}

TEST(Chart, RejectMalformed) {
  for (auto bad :
       {"#PLAYER 4", "#BASE 62", "#00121:01", "#00111:A", "#00111:!-",
        "#00151:01", "#LNTYPE 2", "#00111:01\n#00111:0100",
        "#00111:0001\n#00151:01000100", "#LNOBJ ZZ\n#00111:ZZ",
        "#LNOBJ ZZ\n#00151:0101\n#00211:ZZ", "#IF 1", "#SWITCH 1",
        "#SETRANDOM 2", "#RANDOM 0", "#RANDOM 4294967296", "#RANDOM 1\n#IF 1",
        "#ENDRANDOM", "#ENDIF"}) {
    SCOPED_TRACE(bad);
    EXPECT_THROW(parse(std::string("#00019:01\n") + bad, 0),
                 std::runtime_error);
  }
}

TEST(Chart, ControlBoundaries) {
  std::string source;
  for (int n = 0; n < 300; ++n)
    source += "#RANDOM 1\n#IF 1\n#ENDIF\n";
  auto c = parse(source + "#RANDOM 4294967295\n#00119:01", 0);
  EXPECT_EQ(c.choices.size(), 301u);
  EXPECT_THROW(parse("#RANDOM 1\n#IF 1\n#RANDOM 1\n#ENDIF\n#00119:01", 0),
               std::runtime_error);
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
  for (int i = 0; i < 256; ++i)
    nested += "#RANDOM 1\n#IF 1\n";
  nested += "#00119:01\n";
  for (int i = 0; i < 256; ++i)
    nested += "#ENDIF\n#ENDRANDOM\n";
  EXPECT_EQ(parse(nested, 0).choices.size(), 256u);
  auto deeper = "#RANDOM 1\n#IF 1\n" + nested + "#ENDIF\n#ENDRANDOM\n";
  try {
    parse(deeper, 0);
    FAIL() << "Accepted 257 nested conditions";
  } catch (const std::runtime_error &error) {
    EXPECT_NE(std::string_view(error.what()).find("too deep"),
              std::string_view::npos);
  }
  EXPECT_THROW(parse("#LNOBJ ZZ\n#00119:01ZZZZ", 0), std::runtime_error);
  EXPECT_THROW(parse("#RANDOM 1\n#IF 2\n#SWITCH 1\n#ENDIF\n#00119:01", 0),
               std::runtime_error);
  EXPECT_EQ(parse("#RANDOM 1\n#IF 1\n#RANDOM 1\n#RANDOM "
                  "1\n#ENDRANDOM\n#ENDIF\n#00119:01",
                  0)
                .choices.size(),
            3u);
}
