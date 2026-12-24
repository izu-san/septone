#include "menu_records.hpp"
#include <algorithm>

SongRecord MenuRecords::load(const ConfirmedChart &chart,
                             const std::filesystem::path &database, bool full) {
    SongRecord data;
    try {
        // Match the focused row's lstat check. A changed digest invalidates
        // history and details, but the file is still present.
        data.available = std::filesystem::is_regular_file(
            std::filesystem::symlink_status(chart.path));
        if (!data.available)
            return data;
        auto source = bms::source(chart.path);
        auto id = history::identity(source.bytes, chart.digest);
        if (full)
            try {
                data.slots = replay::slots(
                    (database.empty() ? history::database() : database)
                        .parent_path(),
                    id);
            } catch (const std::exception &) {
                // Launch rechecks availability synchronously.
            }
        history::Summary best;
        try {
            best = history::read(
                database.empty() ? history::database() : database, id, true);
        } catch (const std::exception &) {
            // A broken history database must not hide chart metadata.
        }
        try {
            auto decoded = source.decode(0, true);
            data.details.emplace(decoded, full);
            if (full)
                data.details->loadStage(decoded, chart.path.parent_path());
        } catch (const std::exception &) {
            // A chart outside the playable subset can still have history.
        }
        data.plays = best.plays;
        data.clears = best.clears;
        if (best.lamp) {
            data.lamp = skinLamp(best.lamp->lamp);
        }
        if (best.ex) {
            data.ex = best.ex->ex;
            data.counts = best.ex->counts;
            data.combo = best.combo.value_or(-1);
            if (best.ex->timing) {
                data.early = best.ex->timing->early;
                data.late = best.ex->timing->late;
            }
        }
        if (best.bp)
            data.bp = best.bp->bp;
        return data;
    } catch (const std::exception &) {
        return data;
    }
}

void MenuRecords::updateBars(Selection &skin,
                             const std::filesystem::path &database) {
    if (nearby.valid() &&
        nearby.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        auto bar = nearby.get();
        if (!discard)
            bars.push_back(std::move(bar));
        discard = false;
    }
    std::erase_if(bars, [&](const auto &bar) {
        return !std::ranges::contains(skin.neighbors, bar.row);
    });
    skin.generation = generation;
    skin.summaries = bars;
    if (nearby.valid())
        return;
    for (const auto &row : skin.neighbors) {
        if (std::ranges::contains(bars, row, &BarSummary::row))
            continue;
        try {
            nearby = std::async(std::launch::async, [row, database]() mutable {
                auto data = load(row, database, false);
                BarSummary bar{std::move(row), data.lamp};
                bar.available = data.available;
                if (data.details) {
                    bar.holds =
                        data.details->types[1] || data.details->types[3];
                    bar.level = data.details->level;
                    bar.difficulty = data.details->difficulty;
                }
                return bar;
            });
        } catch (const std::system_error &) {
        }
        break;
    }
}
