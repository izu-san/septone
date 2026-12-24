#pragma once
#include "selection.hpp"
#include <expected>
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
} // namespace course
