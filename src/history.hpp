#pragma once
#include "chart.hpp"
#include "scoring.hpp"
#include <deque>
#include <functional>
#include <stdexcept>

namespace history {
void saveCourse(const std::filesystem::path &, const std::string &, const std::string &);

struct Timing {
    int64_t combo{}, early{}, late{}, seconds{};
    bool operator==(const Timing &) const = default;
};

struct Record {
    std::string id, chart;
    int64_t utc;
    uint32_t seed;
    bms::Mode mode;
    std::string mapping;
    bool loss;
    int ex;
    int64_t bp;
    scoring::Lamp lamp;
    std::array<int64_t, 6> counts{};
    std::string rules;
    Timing timing{};
    bool operator==(const Record &) const = default;
};

std::string competitiveKey(const bms::ChartRules &, int gauge, int shift, int bottom);
// Completed regular plays, newest first. The record is borrowed during the
// call.
void visitCompetitive(const std::filesystem::path &,
                      const std::function<void(int64_t, const Record &)> &);
using Lines = std::array<std::string, 4>;

struct Totals {
    int64_t plays{}, clears{}, notes{};
    int64_t seconds{};
};

Totals totals(const std::filesystem::path &);

struct Summary {
    std::optional<Record> previous, ex, bp, lamp;
    int64_t plays{}, clears{};
    std::optional<int64_t> combo;
    std::string heading() const;
    Lines lines() const;
};

std::string conditions(const bms::ChartRules &);
std::string sha256(std::string_view);
std::string identity(std::string_view bytes, const std::string &expected);
std::filesystem::path database();
Record finish(std::string chart, uint32_t seed, bms::Mode mode, bms::Mapping mapping, bool loss,
              const scoring::Result &, const bms::ChartRules &, int gauge = 2, int shift = 0,
              bool assisted = false, size_t heads = 0, int bottom = 0);

struct AttemptConflict : std::runtime_error {
    using std::runtime_error::runtime_error;
};

Summary save(const std::filesystem::path &, const Record &);
Summary read(const std::filesystem::path &, const std::string &chart, bool competitive = false);

struct Match {
    std::string name;
    int target{};
    std::string parameters;
    bool early{};
    std::string report(int ex) const;
};

void saveMatch(const std::filesystem::path &, const Record &, const Match &);
std::string lastMatch(const std::filesystem::path &, const std::string &);
std::optional<int> bestFor(const std::filesystem::path &, const std::string &, const std::string &);

class Matches {
    using Entry = std::pair<Record, Match>;
    std::deque<Entry> queue, conflicts;

public:
    bool retryable() const {
        return !queue.empty();
    }

    bool conflicted() const {
        return !conflicts.empty();
    }

    bool pending() const {
        return !queue.empty() || !conflicts.empty();
    }

    void submit(const std::filesystem::path &, const Record &, const Match &);
    void retry(const std::filesystem::path &);
};
} // namespace history
