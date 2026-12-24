#pragma once
#include "rivals.hpp"
#include "selection.hpp"
#include <future>
#include <stop_token>

namespace rivals {
// The selection thread owns the active generation. The worker builds a
// replacement from copied inputs and joins before cancellation state expires.
class Menu {
    struct Config {
        int fallback = 65;
        std::vector<Bot> bots{
            {"Pulse", 1}, {"Spin", 1, 4, -2}, {"Hold", 1, -2, 4}};
        bool operator==(const Config &) const = default;
    } active, draft;

    std::filesystem::path database, file, tables;
    std::shared_ptr<const Generation> generation;

    // One outstanding row read. Coalesce navigation to the latest request.
    struct Comparison {
        std::optional<history::Match> match;
        int best = -1;
        std::string targets, gap, previous;
    };

    static Comparison compare(std::shared_ptr<const Generation>,
                              std::filesystem::path, ConfirmedChart,
                              settings::LaneView, int);
    std::future<Comparison> lookup;
    bool requested = false, stale = false, retryAfterRead = false;
    std::stop_source stop;
    std::future<Generation> worker;
    Config building;
    bool saving{};
    int choice = -1, field{};

    // Slot count is fixed for the lifetime of the menu.
    bool rotating() const { return choice == int(active.bots.size()); }

    bool editing = false, invalidFile = false;
    std::optional<ConfirmedChart> row;
    settings::LaneView view;
    std::string warning;
    void start(bool);
    void poll();

public:
    history::Matches writes;
    history::Lines lines;
    std::string heading;
    explicit Menu(std::filesystem::path, std::filesystem::path);

    ~Menu() { stop.request_stop(); }

    void select(int direction);
    bool overlay(std::string &, history::Lines &) const;

    bool editorOpen() const { return editing; }

    void dismiss() { editing = false; }

    void press(int key, bool reverse);
    void update(Selection &, const settings::LaneView &);

    bool enabled() const { return choice >= 0; }

    void resume();
    std::vector<history::Match> confirm(ScoreTarget, const std::string &,
                                        const bms::Chart &,
                                        const settings::LaneView &) const;
};
} // namespace rivals
