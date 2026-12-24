#pragma once
#include "history.hpp"

namespace rivals {
struct Bot {
    bool operator==(const Bot &) const = default;
    std::string name;
    double base{}, scratch{}, ln{}; // Percentage points.
};

struct Target {
    std::string name;
    int ex;
    bool operator==(const Target &) const = default;
};

struct Estimate {
    double baseline{}; // Percent.
    bool provisional{};
    std::vector<Target> targets;

    std::string_view label() const {
        return provisional ? "Provisional target" : "Target";
    }
};

struct Features {
    double scratch{}, ln{};
    static Features from(const bms::Chart &);
};

using Level = std::map<std::string, Features>;

// Construct outside gameplay. Each instance owns its history and table
// snapshot.
class Generation {
    friend class Menu;
    history::Match freeze(const bms::Chart &, size_t, const Estimate &) const;

    struct Sample {
        int64_t latest{};
        std::vector<long double> rates;
    };

    using Key = std::pair<std::string, std::string>;
    std::map<Key, Sample> exact, category;
    std::vector<Level> levels;
    double provisional;
    std::vector<Bot> bots;

public:
    Generation(const std::filesystem::path &, std::vector<Level>, double,
               std::vector<Bot>);
    std::vector<history::Match> rotation(const std::string &,
                                         const bms::Chart &, int gauge = 2,
                                         int shift = 0, int bottom = 0) const;
    history::Match match(const std::string &, const bms::Chart &, size_t,
                         int gauge = 2, int shift = 0, int bottom = 0) const;
    Estimate targets(const std::string &hash, const bms::Chart &, int gauge = 2,
                     int shift = 0, int bottom = 0) const;
};
} // namespace rivals
