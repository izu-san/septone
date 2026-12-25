#pragma once
#include "scoring.hpp"
#include "selection.hpp"
#include <cstdint>
#include <optional>
#include <exception>
#include <expected>
#include <future>
#include <stop_token>

namespace course {
struct Plan {
    std::vector<ConfirmedChart> songs;
    bms::Mode mode{};
    int gauge{};
    // First constraint per reference category: layout, speed, judge, gauge, LN.
    std::array<std::string, 5> rules;
    settings::LaneView apply(settings::LaneView) const;

    bms::Hold fallback() const {
        return rules[4] == "cn"    ? bms::Hold::CN
               : rules[4] == "hcn" ? bms::Hold::HCN
                                   : bms::Hold::LN;
    }
};

struct Description {
    std::array<std::string, 5> rules;
    std::vector<ConfirmedChart> songs;
    bool unsupported{};
};

std::optional<Description> describe(const std::string &payload);

struct Run {
    Plan plan;
    std::string version, id, outcome = "running";
    int64_t utc;
    scoring::CourseGauge gauge;
    std::vector<std::string> stages;
    ResultScores total;
    std::array<int, 6> counts{};
    int notes{};
    SkinFrame aggregate{};
    bool saved = false;
    std::optional<uint64_t> saveAttempt;
    std::string reason;
    size_t activeStage = 1;

    void beginStage() {
        activeStage = stages.size() + 1;
    }

    void withdraw() {
        if (outcome == "running") {
            outcome = "withdrawn";
        }
    }

    int confirmation(int action) const {
        return stages.empty() ? action : -1;
    }

    void interrupt(const std::exception &);
    Run(Plan, std::string);
    void record(const history::Record &, float, bool);
    bool save(const std::filesystem::path &);
};

using Result = std::expected<Plan, std::string>;
Result check(const std::string &payload, bms::Mode mode, int gauge, std::stop_token stop = {});

// The menu thread owns the running request and one replacement. Navigation
// cancels between songs. The future joins before the menu is destroyed.
class Entry {
    struct Request {
        std::string data;
        bms::Mode mode;
        int gauge;
        bool operator==(const Request &) const = default;
    };

    std::future<Result> pending;
    std::stop_source cancel;
    std::optional<Request> active, next;
    std::optional<Plan> ready;

public:
    history::Lines lines{};

    ~Entry() {
        clear();
    }

    void clear();

    bool checking() const {
        return ready || next || (active && !cancel.stop_requested());
    }

    std::optional<Plan> take();
    void poll();
    void start(const std::string &, const settings::LaneView &);
};
} // namespace course
