#include "stage.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <format>
#include <fstream>
#include <gtest/gtest.h>
#include <sstream>

namespace {
using namespace scoring;
const std::filesystem::path root(REFERENCE_DIR);

void windows(std::istream &in) {
    for (int rate : {100, 400})
        for (std::string type :
             {"NOTE", "LONGNOTE_END", "SCRATCH", "LONGSCRATCH_END"}) {
            int actual;
            std::string name;
            ASSERT_TRUE(in >> actual >> name);
            ASSERT_EQ(actual, rate);
            ASSERT_EQ(name, type);
            int lane = type.contains("SCRATCH") ? 7 : 0;
            bool tail = type.ends_with("_END");
            for (int sign : {-1, 1}) {
                std::array<int, 4> limits;
                for (auto &v : limits)
                    ASSERT_TRUE(in >> v);
                int emptyLimit;
                ASSERT_TRUE(in >> emptyLimit);
                if (!tail) {
                    // The scan excludes the early endpoint. A previously consumed
                    // head remains eligible through the inclusive late endpoint.
                    for (int rank = 25; rank <= 125; rank++)
                        for (int delta : {-1, 0, 1}) {
                            Note note{lane, 1000000};
                            int offset = emptyLimit + delta;
                            std::vector<Edge> edges;
                            if (sign < 0)
                                edges = {{lane, note.start},
                                         {lane, note.start + 1, false}};
                            edges.push_back({lane, note.start - offset});
                            auto r = evaluate(std::span(&note, 1), edges,
                                              {.total = 240,
                                               .rank = rank,
                                               .custom = rate == 400});
                            bool hit = sign > 0 ? delta < 0 : delta >= 0;
                            ASSERT_EQ(r.trace.size(), 1 + size_t(hit));
                            if (hit) {
                                const auto &event = r.trace.at(sign < 0);
                                ASSERT_EQ(event.grade, Grade::Empty);
                                ASSERT_EQ(event.offset, offset);
                            }
                        }
                }
                if (tail && sign < 0)
                    continue; // Held ordinary LNs settle before late releases.
                for (int rank = 25; rank <= 125; rank++)
                    for (int boundary : limits)
                        for (int delta : {-1, 0, 1}) {
                            int offset = boundary * rank / 100 + delta;
                            int grade = 0;
                            while (grade < 4 &&
                                   sign * offset >
                                       sign * limits[grade] * rank / 100)
                                ++grade;
                            if (grade == 4) {
                                // Beyond BAD a head can still give an empty POOR before
                                // expiry. An early ordinary release bottoms out at BAD.
                                bool empty = sign > 0 || offset >= emptyLimit;
                                grade = int(tail    ? Grade::Bad
                                            : empty ? Grade::Empty
                                                    : Grade::Miss);
                            }
                            Note note{lane, 1000000};
                            std::vector<Edge> edges;
                            if (tail) {
                                note.end = 2000000;
                                edges.push_back({lane, note.start});
                                edges.push_back(
                                    {lane, *note.end - offset, false});
                            } else
                                edges.push_back({lane, note.start - offset});
                            auto result = evaluate(std::span(&note, 1), edges,
                                                   {.total = 240,
                                                    .rank = rank,
                                                    .custom = rate == 400});
                            ASSERT_FALSE(result.trace.empty());
                            ASSERT_EQ(int(result.trace.front().grade), grade)
                                << type << " " << rate << " " << rank << " "
                                << offset;
                            ASSERT_EQ(result.trace.front().offset, offset);
                        }
            }
        }
}

void gauges(std::istream &in) {
    for (int block = 0; block < 15; block++) {
        double total;
        std::string grades;
        ASSERT_TRUE(in >> total >> grades);
        SCOPED_TRACE(grades);
        std::vector<Note> notes;
        std::vector<Edge> edges;
        constexpr int offsets[]{0, 40000, 100000, 200000, 0, 400000};
        for (char c : grades) {
            ASSERT_GE(c, '0');
            ASSERT_LE(c, '5');
            auto time = int64_t(notes.size() + 1) * 1000000;
            if (c != '5')
                notes.push_back({0, time});
            if (c == '4')
                continue;
            auto at = time - offsets[c - '0'];
            edges.push_back({0, at});
            edges.push_back({0, at + 1, false});
        }
        ASSERT_EQ(notes.size(), 24);
        std::vector<std::array<uint32_t, 6>> levels(grades.size());
        for (auto &row : levels) {
            for (auto &v : row)
                ASSERT_TRUE(in >> v);
            char dot;
            ASSERT_TRUE(in >> dot);
            ASSERT_EQ(dot, '.');
        }
        for (int gauge = 0; gauge < 6; gauge++)
            for (int shift = 0; shift < 5; shift++)
                for (int bottom = 0; bottom < 6; bottom++) {
                    SCOPED_TRACE(std::format("{} {} {} {}", total, gauge, shift,
                                             bottom));
                    auto result = evaluate(notes, edges,
                                           {total, 100, Gauge(gauge),
                                            Shift(shift), Gauge(bottom)});
                    std::string actual, expected;
                    size_t i = 0;
                    for (auto &event : result.trace) {
                        ASSERT_EQ(int(event.grade), grades.at(i) - '0');
                        for (int g = 0; g < 6; g++)
                            ASSERT_EQ(std::bit_cast<uint32_t>(event.levels[g]),
                                      levels.at(i)[g])
                                << i << " " << g;
                        actual += char('0' + int(event.active));
                        ++i;
                    }
                    // ClearType inserts NoPlay and AssistEasy before the gauge clears.
                    int clear =
                        result.lamp == Lamp::Failed ? 1 : int(result.lamp) + 2;
                    actual += std::format("/{}/{}", int(result.stopped), clear);
                    ASSERT_TRUE(in >> expected);
                    ASSERT_EQ(actual, expected);
                }
    }
}

void buttons(std::istream &in) {
    std::ifstream cases(root / "buttons.txt");
    audio::Song silence;
    int count = 0;
    for (std::string line; std::getline(cases, line);) {
        SCOPED_TRACE(line);
        std::istringstream input(line);
        int custom, gauge;
        ASSERT_TRUE(input >> custom >> gauge);
        auto chart = bms::load(root / (custom ? "widened.bms" : "outcomes.bms"),
                               0, true);
        play::Timeline timeline(chart);
        play::Attempt attempt(timeline, silence,
                              bms::layout(bms::Mode::Normal, 0),
                              {.assist = custom, .gauge = gauge});
        std::array<float, 2> output{};
        attempt.engine.mix(output, 0);
        std::vector<Edge> edges;
        int time, a, b;
        while (input >> time) {
            ASSERT_TRUE(input >> a >> b);
            for (int key : {a, b})
                if (key) {
                    edges.push_back({std::min(7, std::abs(key) - 1), time,
                                     key > 0, std::abs(key) == 9 ? -1 : 1});
                    attempt.button(std::abs(key) == 9
                                       ? settings::SecondScratch
                                       : settings::Key1 + std::abs(key) - 1,
                                   key > 0, time);
                }
            // Advance the live judgment watermark exactly through this checkpoint.
            attempt.tick(time + 20000);
            auto &r = attempt.result();
            std::array<int, 6> counts{};
            for (auto &e : r.trace)
                ++counts.at(int(e.grade));
            std::string actual = std::to_string(time);
            for (int v : counts)
                actual += std::format(" {}", v);
            auto last = r.trace.empty() ? nullptr : &r.trace.back();
            actual += std::format(
                " {} {} {} {}", last ? last->combo : 0, last ? last->ex : 0,
                last ? std::lround(last->levels.at(gauge) * 100)
                     : (gauge < 3 ? 2000L : 10000L),
                int(r.stopped));
            std::string expected;
            ASSERT_TRUE(std::getline(in >> std::ws, expected));
            EXPECT_EQ(actual, expected);
            auto offline = evaluate(timeline.notes, edges,
                                    {.total = timeline.rules.total,
                                     .rank = timeline.rules.rank,
                                     .selected = Gauge(gauge),
                                     .custom = bool(custom)});
            std::erase_if(offline.trace,
                          [time](const auto &e) { return e.time > time; });
            EXPECT_EQ(offline.trace, r.trace);
            ++count;
        }
    }
    EXPECT_EQ(count, 52);
}

TEST(Reference, JudgmentOutcomes) {
    std::ifstream in(root / "outcomes.txt");
    ASSERT_NO_FATAL_FAILURE(windows(in));
    ASSERT_NO_FATAL_FAILURE(gauges(in));
    ASSERT_NO_FATAL_FAILURE(buttons(in));
    EXPECT_TRUE((in >> std::ws).eof());
}
} // namespace
