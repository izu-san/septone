#include "scoring.hpp"
#include <algorithm>
#include <gtest/gtest.h>
using namespace scoring;

namespace {
Result run(std::vector<Note> n, std::vector<Edge> e, Rules r = {240}) {
    return evaluate(n, e, r);
}

TEST(Scoring, Windows) {
    for (int lane : {0, 7})
        for (int rank : {25, 75, 100, 125}) {
            int add = lane ? 10 : 0;
            for (int sign : {-1, 1})
                for (int delta : {-1, 0, 1}) {
                    int i = 0;
                    for (int ms : {20, 60, 150, sign > 0 ? 220 : 280}) {
                        auto offset = sign * ((ms + add) * 10 * rank + delta);
                        auto r = run({{lane, 1000000}},
                                     {{lane, 1000000 - offset}}, {240, rank});
                        ASSERT_FALSE(r.trace.empty());
                        auto expected =
                            i == 3 && delta > 0
                                ? (sign > 0 || rank == 25 ? Grade::Empty
                                                          : Grade::Miss)
                                : Grade(i + (delta > 0));
                        EXPECT_EQ(r.trace.front().grade, expected);
                        EXPECT_EQ(r.trace.front().offset, offset);
                        ++i;
                    }
                }
        }
}

TEST(Scoring, GaugeReference) {
    std::vector<Note> notes;
    for (int i = 1; i <= 12; i++)
        notes.push_back({0, i * 1000000});
    auto r = run(notes, {{0, 1000000},
                         {0, 1100000, false},
                         {0, 1950000},
                         {0, 1960000, false},
                         {0, 2900000},
                         {0, 2910000, false},
                         {0, 3000000},
                         {0, 3010000, false},
                         {0, 3800000},
                         {0, 3900000, false},
                         {0, 12000000}});
    std::vector<std::array<float, 6>> oracle = {
        {40, 40, 40, 100, 100, 100}, {60, 60, 60, 100, 100, 100},
        {70, 70, 70, 100, 100, 100}, {69.5, 69, 68, 95, 92, 90},
        {68, 67.5, 65, 90, 84, 0},   {65, 63, 59, 80, 68, 0},
        {62, 58.5, 53, 70, 52, 0},   {59, 54, 47, 60, 36, 0},
        {56, 49.5, 41, 50, 20, 0},   {53, 45, 35, 40, 4, 0},
        {50, 40.5, 29, 32, 0, 0},    {47, 36, 23, 25, 0, 0},
        {67, 56, 43, 25.15f, 0, 0}};
    ASSERT_EQ(r.trace.size(), oracle.size());
    for (size_t i = 0; i < oracle.size(); ++i)
        EXPECT_EQ(r.trace[i].levels, oracle[i]);
    EXPECT_EQ(r.trace.back().ex, 5);
}

TEST(Scoring, ComboAndEmpty) {
    for (int delta : {0, 1}) {
        auto a = run({{0, 0}, {0, 160000}}, {{0, 150000 + delta}});
        EXPECT_EQ(a.trace.at(0).note, delta);
        auto b = run({{0, 500000}}, {{0, delta},
                                     {0, 5, false},
                                     {0, 500000},
                                     {0, 500001, false},
                                     {0, 500002}});
        EXPECT_EQ(b.trace.size(), 2 + delta);
        EXPECT_EQ(b.trace.at(1 + delta).grade, Grade::Empty);
        EXPECT_EQ(b.lamp, Lamp::Max);
    }
}

TEST(Scoring, Ends) {
    for (int rank : {25, 100, 125})
        for (int lane : {0, 7}) {
            int i = 0;
            for (int ms : {120, 160, 200, 220}) {
                for (int delta : {-1, 0, 1}) {
                    int early = (ms + (lane ? 10 : 0)) * 10 * rank + delta;
                    auto r = run({{lane, 0, 1000000}},
                                 {{lane, 0}, {lane, 1000000 - early, false}},
                                 {240, rank});
                    ASSERT_EQ(r.trace.size(), 1);
                    EXPECT_EQ(r.trace[0].grade,
                              Grade(std::min(3, i + (delta > 0))));
                    EXPECT_EQ(r.trace[0].offset, early);
                }
                ++i;
            }
        }
    auto held = run({{0, 0, 500000}}, {{0, 40000}});
    EXPECT_EQ(held.trace.at(0).time, 500001);
    EXPECT_EQ(held.lamp, Lamp::Perfect);
    auto released = run({{0, 0, 500000}}, {{0, 80000}, {0, 500000, false}});
    EXPECT_EQ(released.trace.at(0).offset, -80000);
    EXPECT_EQ(released.lamp, Lamp::FullCombo);
}

TEST(Scoring, Shift) {
    std::vector<Note> notes{{0, 0}, {1, 1000000}};
    for (auto mode : {Shift::None, Shift::Continue, Shift::Survival,
                      Shift::Best, Shift::Under}) {
        auto r = run(notes, {{1, 1000000}}, {240, 100, Gauge::Hazard, mode});
        EXPECT_EQ(r.stopped, mode == Shift::None);
        EXPECT_EQ(r.trace.size(), r.stopped ? 1 : 2);
        EXPECT_EQ(r.lamp, mode == Shift::Survival ? Lamp::Normal
                          : mode >= Shift::Best   ? Lamp::ExHard
                                                  : Lamp::Failed);
    }
    EXPECT_EQ(
        run(notes, {{1, 1000000}}, {240, 100, Gauge::Easy, Shift::Under}).lamp,
        Lamp::Easy);
    EXPECT_EQ(
        run(notes, {{1, 1000000}}, {240, 100, Gauge::Normal, Shift::Best}).lamp,
        Lamp::ExHard);
    EXPECT_EQ(run(notes, {{1, 1000000}}, {132}).lamp, Lamp::Normal);
    EXPECT_EQ(run(notes, {{1, 1000000}}, {131.99998}).lamp, Lamp::Failed);
    EXPECT_EQ(run(notes, {{1, 1000000}}, {132}).trace.at(1).levels[3], 90);
    auto chord = run({{0, 0}, {1, 0}}, {{0, 160000}, {1, 160000}},
                     {240, 100, Gauge::Hazard});
    ASSERT_EQ(chord.trace.size(), 2u);
    EXPECT_TRUE(chord.stopped);
}

TEST(Scoring, Invalid) {
    EXPECT_THROW(run({}, {}), std::invalid_argument);
    EXPECT_THROW(run({{0, 0, 10}, {0, 10}}, {}), std::invalid_argument);
    EXPECT_THROW(run({{0, 0}}, {{8, 0}}), std::invalid_argument);
    EXPECT_THROW(run({{0, 0}}, {{0, 0, false}}), std::invalid_argument);
    EXPECT_THROW(run({{0, 0}}, {{0, 0}, {0, 1}}), std::invalid_argument);
    EXPECT_THROW(run({{0, 0}}, {{0, 0}, {0, -1, false}}),
                 std::invalid_argument);
    EXPECT_THROW(run({{0, 0}}, {}, {0}), std::invalid_argument);
}

TEST(Scoring, RecoveryAndFallback) {
    std::vector<Note> notes;
    for (int i = 0; i < 20; i++)
        notes.push_back({0, i * 1000000});
    auto dead =
        run(notes, {}, {240, 100, Gauge::Hard, Shift::Best, Gauge::Easy});
    EXPECT_EQ(dead.trace.back().active, Gauge::Easy);
    EXPECT_EQ(dead.trace.back().levels,
              (std::array<float, 6>{2, 2, 2, 0, 0, 0}));
    auto miss = run({{0, 0, 500000}}, {});
    ASSERT_EQ(miss.trace.size(), 1);
    EXPECT_EQ(miss.trace[0].grade, Grade::Miss);
    auto assist =
        run({{0, 0}, {1, 1000000}}, {{1, 1000000}}, {86, 100, Gauge::Assist});
    EXPECT_EQ(assist.lamp, Lamp::LightAssistEasy);
    auto hard =
        run({{0, 0}, {1, 1000000}}, {{1, 1000000}}, {160.1, 100, Gauge::Hard});
    EXPECT_EQ(hard.trace.back().levels[3], 90.1f);
    EXPECT_EQ(hard.lamp, Lamp::Hard);
}

TEST(Scoring, ShiftAndHoldTiming) {
    std::vector<Note> notes;
    for (int i = 0; i < 20; i++)
        notes.push_back({0, i * 1000000});
    for (auto mode : {Shift::Best, Shift::Under}) {
        auto r = run(notes, {}, {240, 100, Gauge::Hazard, mode, Gauge::Hard});
        EXPECT_FALSE(r.stopped);
        EXPECT_EQ(r.trace.size(), 20);
        ASSERT_EQ(r.trace.at(0).active, Gauge::ExHard);
        EXPECT_EQ(r.trace.at(5).active, Gauge::ExHard);
        EXPECT_EQ(r.trace.at(6).active, Gauge::Hard);
        EXPECT_EQ(r.trace.at(12).levels[3], 1);
        EXPECT_EQ(r.trace.at(13).levels[3], 0);
        EXPECT_EQ(r.trace.back().active, Gauge::Hard);
        EXPECT_EQ(r.trace.back().levels[3], 0);
        EXPECT_EQ(r.lamp, Lamp::Failed);
    }
    auto fallback =
        run(notes, {}, {240, 100, Gauge::Easy, Shift::Under, Gauge::Normal});
    EXPECT_EQ(fallback.trace.front().active, Gauge::Easy);
    auto bad = run({{0, 0, 1000000}}, {{0, 180000}, {0, 850000, false}},
                   {240, 100, Gauge::Hazard});
    ASSERT_EQ(bad.trace.size(), 1);
    EXPECT_EQ(bad.trace.front().time, 850000);
    EXPECT_EQ(bad.trace.front().offset, -180000);
    EXPECT_EQ(bad.trace.front().grade, Grade::Bad);
    EXPECT_TRUE(bad.stopped);
    for (int rank : {25, 100, 125})
        for (int lane : {0, 7})
            for (int delta : {-1, 0, 1}) {
                auto late = (lane ? 160000 : 150000) + delta;
                auto r = run({{lane, 0}},
                             {{lane, 0}, {lane, 1, false}, {lane, late}},
                             {240, rank});
                ASSERT_EQ(r.trace.size(), delta > 0 ? 1 : 2);
                if (delta <= 0)
                    EXPECT_EQ(r.trace.back().grade, Grade::Empty);
            }
}
} // namespace

TEST(Scoring, ChargeEnds) {
    for (auto type : {bms::Hold::CN, bms::Hold::HCN}) {
        std::vector<Note> notes{{0, 0, 1000000, type}};
        for (auto [offset, grade] :
             std::initializer_list<std::pair<int, Grade>>{
                 {120000, Grade::PG},
                 {120001, Grade::Great},
                 {-160000, Grade::Great},
                 {-160001, Grade::Good},
                 {200001, Grade::Bad},
                 {220001, Grade::Miss},
                 {-280000, Grade::Bad},
                 {-280001, Grade::Miss}}) {
            auto r = run(notes, {{0, 0}, {0, 1000000 - offset, false}});
            ASSERT_EQ(r.trace.size(), 2u);
            EXPECT_EQ(r.trace[1].grade, grade);
        }
        auto missed = run(notes, {});
        ASSERT_EQ(missed.trace.size(), 2u);
        EXPECT_EQ(missed.trace[1].grade, Grade::Miss);
    }
}

TEST(Scoring, HellChargeTicks) {
    std::array notes{Note{7, 0, 1500000, bms::Hold::HCN}};
    for (int dir : {1, -1}) {
        Live live(notes, {40});
        live.input({7, 0, true, dir});
        live.advance(200000);
        EXPECT_TRUE(live.result().ticks.empty());
        live.advance(200001);
        ASSERT_EQ(live.result().ticks.size(), 1u);
        EXPECT_FLOAT_EQ(live.result().ticks.back().levels[2], 50);
        live.input({7, 200002, false, dir});
        live.advance(400002);
        EXPECT_EQ(live.result().ticks.size(), 1u);
        live.advance(400005);
        ASSERT_EQ(live.result().ticks.size(), 2u);
        EXPECT_FLOAT_EQ(live.result().ticks.back().levels[2], 42.5);
        live.input({7, 500000, true, -dir});
        live.advance(1500000);
        EXPECT_EQ(live.result().ticks.size(), 6u);
        EXPECT_FALSE(live.passing(7));
        auto r = evaluate(notes,
                          std::array{Edge{7, 0, true, dir},
                                     Edge{7, 1400000, false, dir},
                                     Edge{7, 1410000, true, dir},
                                     Edge{7, 1500000, true, -dir}},
                          {40});
        ASSERT_EQ(r.trace.size(), 2u);
        EXPECT_EQ(r.lamp, Lamp::Max);
        EXPECT_EQ(r.trace.back().time, 1500000);
    }
}

TEST(Scoring, AdjacentHellChargeBodies) {
    std::array notes{Note{0, 0, 300000, bms::Hold::HCN},
                     Note{0, 310000, 1500000, bms::Hold::HCN}};
    Live live(notes, {40});
    live.input({0, 170000});
    live.advance(290000);
    EXPECT_EQ(live.passing(0), 0);
    live.advance(510001);
    EXPECT_EQ(live.passing(0), 1);
    ASSERT_EQ(live.result().ticks.size(), 1u);
    EXPECT_EQ(live.result().ticks.front().time, 510001);
    Live early(notes, {40});
    early.input({0, 0});
    early.input({0, 150000, false});
    early.input({0, 190000});
    early.advance(200001);
    EXPECT_EQ(early.passing(0), 0);
    // The release checkpoint spends one microsecond under negative pressure
    // before the GOOD tail enables gain again.
    EXPECT_TRUE(early.result().ticks.empty());
    early.advance(200003);
    ASSERT_EQ(early.result().ticks.size(), 1u);
    EXPECT_EQ(early.result().ticks.front().time, 200003);
}

TEST(Scoring, MissedHellChargeSurvival) {
    std::array notes{Note{0, 0, 6000000, bms::Hold::HCN}};
    auto failed = evaluate(notes, {}, {40, 100, Gauge::ExHard});
    EXPECT_TRUE(failed.stopped);
    EXPECT_EQ(failed.lamp, Lamp::Failed);
    ASSERT_EQ(failed.trace.size(), 2u);
    ASSERT_FALSE(failed.ticks.empty());
    EXPECT_EQ(failed.ticks.back().levels[4], 0);
    auto recovered =
        evaluate(notes, std::array{Edge{0, 600000}}, {40, 100, Gauge::ExHard});
    EXPECT_FALSE(recovered.stopped);
    EXPECT_EQ(recovered.lamp, Lamp::ExHard);
}

TEST(Scoring, FifoCheckpoint) {
    std::array notes{Note{0, 0}, Note{1, 160000}, Note{2, 160001}};
    for (auto shift : {Shift::None, Shift::Survival, Shift::Continue,
                       Shift::Best, Shift::Under})
        for (int first : {0, 1}) {
            Rules rules{240, 100, Gauge::Hazard, shift};
            std::array edges{Edge{first, 160000}, Edge{1 - first, 160000},
                             Edge{2, 160001}};
            auto result = evaluate(notes, edges, rules);
            Live live(notes, rules);
            for (auto edge : edges)
                live.input(edge);
            live.advance(500000);
            EXPECT_EQ(live.result().trace, result.trace);
            EXPECT_EQ(result.stopped, shift == Shift::None);
            ASSERT_EQ(result.trace.size(), result.stopped ? 2u : 3u);
            auto active = shift == Shift::Survival ? Gauge::Normal
                          : shift == Shift::Best || shift == Shift::Under
                              ? Gauge::ExHard
                              : Gauge::Hazard;
            EXPECT_EQ(result.trace[0].active, active);
            EXPECT_EQ(result.trace[1].active, active);
            EXPECT_EQ(result.trace[1].levels[5], 0);
            EXPECT_EQ(result.trace[1].ex, 2);
            EXPECT_EQ(result.trace[1].combo, 1 - first);
        }
    auto misses = run({{0, 0}, {1, 0}, {2, 1}}, {}, {240, 100, Gauge::Hazard});
    ASSERT_EQ(misses.trace.size(), 2u);
    EXPECT_EQ(misses.trace.back().note, 1u);
    for (int lane : {0, 1}) {
        auto batch =
            run({{lane, 0, 1000000}, {1 - lane, 720000}},
                {{lane, 0}, {lane, 900000, false}}, {240, 100, Gauge::Hazard});
        ASSERT_EQ(batch.trace.size(), 2u);
        EXPECT_EQ(batch.trace[lane].grade, Grade::PG);
        EXPECT_EQ(batch.trace[1 - lane].grade, Grade::Miss);
    }
}

TEST(Scoring, PendingRelease) {
    for (int lane : {0, 7}) {
        std::array notes{Note{lane, 1000000, 2000000}};
        Live live(notes, {240});
        live.input({lane, 1000000});
        live.input({lane, 1850000, false});
        live.advance(2000000);
        EXPECT_TRUE(live.result().trace.empty());
        live.advance(2000001);
        ASSERT_EQ(live.result().trace.size(), 1u);
        EXPECT_EQ(live.result().trace.front().grade, Grade::Great);
        EXPECT_EQ(live.result().trace.front().offset, 150000);
        auto retry =
            evaluate(notes,
                     std::array{Edge{lane, 1000000}, Edge{lane, 1850000, false},
                                Edge{lane, 1900000}},
                     {240});
        ASSERT_EQ(retry.trace.size(), 1u);
        EXPECT_EQ(retry.trace.front().grade, Grade::PG);
        EXPECT_EQ(retry.trace.front().time, 2000001);
    }
    for (int dir : {1, -1})
        for (int delta : {-1, 0, 1}) {
            std::vector<Edge> edges{{7, 0, true, dir},
                                    {7, 200000, false, dir},
                                    {7, 200000 + delta, true, -dir},
                                    {7, 300000, false, -dir}};
            if (delta < 0)
                std::swap(edges[1], edges[2]);
            auto r = run({{7, 0, 1000000}}, edges);
            ASSERT_EQ(r.trace.size(), 1u);
            EXPECT_EQ(r.trace.front().grade,
                      delta == 0 ? Grade::PG : Grade::Bad);
            EXPECT_EQ(r.trace.front().time, delta == 0 ? 1000001 : 200000);
        }
}

TEST(Scoring, WidenedScratchCombo) {
    for (int dir : {1, -1})
        for (int late : {250000, 250001, 279999, 280000, 280001})
            for (int early : {229999, 230000, 230001}) {
                auto r =
                    run({{7, 0}, {7, late + early}}, {{7, late, true, dir}},
                        {.total = 240, .custom = true});
                EXPECT_EQ(r.trace.at(0).note,
                          size_t(late > 280000 && early <= 230000));
            }
}

TEST(Scoring, CourseCarry) {
    Rules rules{240, 100, Gauge::Hard};
    rules.course = CourseGauge{};
    auto first = run({{1, 1000000}}, {}, rules);
    ASSERT_FALSE(first.stopped);
    EXPECT_FLOAT_EQ(first.trace.back().levels[3], 97);
    rules.course->initial = 1.2f;
    EXPECT_TRUE(run({{1, 1000000}}, {}, rules).stopped);
    rules.course->initial = 1.21f;
    EXPECT_FALSE(run({{1, 1000000}}, {}, rules).stopped);
}

TEST(Scoring, CourseProfilesAndWindows) {
    using G = CourseGauge;
    Rules rules{240, 100, Gauge::Hard};
    for (auto [profile, expected] :
         std::array<std::pair<G::Profile, float>, 5>{{{G::Five, 95},
                                                      {G::Seven, 90},
                                                      {G::Nine, 90},
                                                      {G::Keyboard, 90},
                                                      {G::LR2, 80}}}) {
        rules.course = G{profile, 100, 2};
        auto miss = run({{1, 1000000}}, {}, rules);
        EXPECT_FLOAT_EQ(miss.trace.at(0).levels[3], expected);
    }
    rules.course = G{G::Seven, 50, 0, Grade::Great};
    EXPECT_EQ(run({{1, 1000000}}, {{1, 900000}}, rules).trace.at(0).grade,
              Grade::Bad);
    rules.course->limit = Grade::PG;
    EXPECT_EQ(run({{1, 1000000}}, {{1, 950000}}, rules).trace.at(0).grade,
              Grade::Bad);
    EXPECT_EQ(run({{1, 1000000}}, {{1, 980000}}, rules).trace.at(0).grade,
              Grade::PG);
}
