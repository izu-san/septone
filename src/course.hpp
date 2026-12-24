#pragma once
#include "selection.hpp"
#include <expected>
#include <future>
#include <stop_token>

namespace course {
struct Plan {
  std::vector<ConfirmedChart> songs;
  int mode{}, gauge{};
  // First constraint per reference category: layout, speed, judge, gauge, LN.
  std::array<std::string, 5> rules;
  history::Lines summary() const;
};
using Result = std::expected<Plan, std::string>;
Result check(const std::string &payload, int mode, int gauge,
             std::stop_token stop = {});

// The menu thread owns the running request and one replacement. Navigation
// cancels between songs. The future joins before the menu is destroyed.
class Entry {
  struct Request {
    std::string data;
    int mode, gauge;
    bool operator==(const Request &) const = default;
  };
  std::future<Result> pending;
  std::stop_source cancel;
  std::optional<Request> active, next;

public:
  history::Lines lines{};
  ~Entry() { clear(); }
  void clear();
  void poll();
  void start(const std::string &, const settings::LaneView &);
};
} // namespace course
