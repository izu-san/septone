#pragma once
#include "chart.hpp"
#include "scoring.hpp"
namespace history {
struct Record {
  std::string id, chart;
  int64_t utc;
  uint32_t seed;
  int mode;
  std::string mapping;
  bool loss;
  int ex;
  int64_t bp;
  scoring::Lamp lamp;
  std::array<int64_t, 6> counts{};
  std::string rules;
  bool operator==(const Record &) const = default;
};
using Lines = std::array<std::string, 4>;
struct Summary {
  std::optional<Record> previous, ex, bp, lamp;
  std::string heading() const;
  Lines lines() const;
};
class Browser {
public:
  std::string hint() const;
  // One chart per browser. Positive steps move toward older groups.
  Summary read(const std::filesystem::path &, const std::string &chart,
               int step = 0);

private:
  int64_t index = 0, groups = 0;
};
std::string conditions(const bms::ChartRules &);
std::string identity(std::string_view bytes, const std::string &expected);
std::filesystem::path database();
Record finish(std::string chart, uint32_t seed, int mode, bms::Mapping mapping,
              bool loss, const scoring::Result &, const bms::ChartRules &);
Summary save(const std::filesystem::path &, const Record &);
Summary read(const std::filesystem::path &, const std::string &chart);
} // namespace history
