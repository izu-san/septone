#pragma once
#include "history.hpp"
#include "selection.hpp"
#include <future>

// Poll on the selection thread. At most one worker owns a copied path and
// digest. Drop superseded results and join the last read at window shutdown.
class MenuRecords {
  std::future<SongRecord> pending;
  std::optional<ConfirmedChart> requested;
  bool dirty = false;

public:
  SongRecord current;
  void reset() {
    requested.reset();
    current = {};
    dirty = true;
  }
  void poll(const std::optional<ConfirmedChart> &row,
            const std::filesystem::path &database = {}) {
    if (row != requested) {
      requested = row;
      current = {};
      dirty = true;
    }
    if (pending.valid()) {
      if (pending.wait_for(std::chrono::seconds(0)) !=
          std::future_status::ready)
        return;
      auto data = pending.get();
      if (!dirty)
        current = data;
    }
    if (!dirty || !row)
      return;
    dirty = false;
    try {
      pending = std::async(std::launch::async, [chart = *row, database] {
        try {
          auto source = bms::source(chart.path);
          auto id = history::identity(source.bytes, chart.digest);
          auto best = history::read(
              database.empty() ? history::database() : database, id);
          SongRecord data;
          data.plays = best.plays;
          data.clears = best.clears;
          if (best.lamp) {
            constexpr int lamps[] = {1, 3, 4, 5, 6, 7, 8, 9, 10};
            data.lamp = lamps[static_cast<int>(best.lamp->lamp)];
          }
          if (best.ex) {
            data.ex = best.ex->ex;
            data.counts = best.ex->counts;
          }
          if (best.bp)
            data.bp = best.bp->bp;
          return data;
        } catch (const std::exception &) {
          return SongRecord{};
        }
      });
    } catch (const std::system_error &) {
    }
  }
};
