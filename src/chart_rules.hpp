#pragma once
#include <cstddef>
#include <optional>
#include <string>

namespace bms {
enum class RankKind { Rank, DefExRank, Bmson };

constexpr bool supportedRules(int rank, double total) {
  return rank >= 25 && rank <= 125 && total > 0 && total <= 1000000;
}

struct ChartRules {
  RankKind kind = RankKind::Rank;
  std::optional<int> rawRank;
  std::optional<double> rawTotal;
  int rank = 0;
  double total = 0;
  void resolve(std::size_t heads, std::size_t rankLine = 0);
  std::string label() const;
  bool supported() const { return supportedRules(rank, total); }
  bool operator==(const ChartRules &) const = default;
};
} // namespace bms
