#pragma once
#include "history.hpp"
#include "replay.hpp"
#include "selection.hpp"
#include <future>

// Poll on the selection thread. One worker per request class owns a copied path
// and digest. Drop superseded results and join the last read at window
// shutdown.
class MenuRecords {
    std::future<SongRecord> pending;
    std::optional<ConfirmedChart> requested;
    bool dirty = false;
    unsigned cycles{};
    static SongRecord load(const ConfirmedChart &,
                           const std::filesystem::path &, bool full);
    // At most one additional read for the visible neighbors. Never cache
    // images or full records for these rows.
    std::future<BarSummary> nearby;
    unsigned generation{};
    bool discard = false;
    std::vector<BarSummary> bars;

    // Read aggregate statistics once per selection session, independently
    // of the highlighted row. Invalidate on return from play.
    std::future<std::optional<history::Totals>> summary;
    bool refresh = true;

public:
    std::optional<history::Totals> totals;
    SongRecord current;
    void updateBars(Selection &skin,
                    const std::filesystem::path &database = {});

    // A launch can beat the asynchronous metadata read.
    int selectedReplay(unsigned mask) const {
        if (current.selectedSlot >= 0)
            return current.selectedSlot;
        int slot = replay::next(mask, -1);
        for (unsigned i = 0; i < cycles; ++i)
            slot = replay::next(mask, slot);
        return slot;
    }

    void cycleReplay() {
        if (!requested)
            return;
        if (dirty || pending.valid())
            ++cycles;
        else
            current.selectedSlot =
                replay::next(current.slots, current.selectedSlot);
    }

    void reset() {
        cycles = 0;
        ++generation;
        bars.clear();
        discard = nearby.valid();
        requested.reset();
        totals.reset();
        refresh = true;
        current = {};
        dirty = true;
    }

    void poll(const std::optional<ConfirmedChart> &row,
              const std::filesystem::path &database = {}) {
        if (summary.valid() && summary.wait_for(std::chrono::seconds(0)) ==
                                   std::future_status::ready) {
            auto result = summary.get();
            if (!refresh)
                totals = result;
        }
        if (refresh && !summary.valid()) {
            try {
                summary = std::async(
                    std::launch::async,
                    [database]() -> std::optional<history::Totals> {
                        try {
                            return history::totals(database.empty()
                                                       ? history::database()
                                                       : database);
                        } catch (const std::exception &) {
                            return std::nullopt;
                        }
                    });
                refresh = false;
            } catch (const std::system_error &) {
            }
        }
        if (row != requested) {
            requested = row;
            cycles = 0;
            current = {};
            dirty = true;
        }
        if (pending.valid()) {
            if (pending.wait_for(std::chrono::seconds(0)) !=
                std::future_status::ready)
                return;
            auto data = pending.get();
            if (!dirty) {
                current = std::move(data);
                current.selectedSlot = selectedReplay(current.slots);
                cycles = 0;
            }
        }
        if (!dirty || !row)
            return;
        try {
            pending = std::async(std::launch::async, [chart = *row, database] {
                return load(chart, database, true);
            });
            dirty = false;
        } catch (const std::system_error &) {
        }
    }
};
