#include "rivals.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <numeric>
#include <stdexcept>

namespace rivals {
namespace {
// Both stored and requested keys use the validated normal-<family>-r... suffix.
std::string family(const std::string &key) {
    auto begin = key.find("normal-");
    return key.substr(begin, key.find("-r", begin) - begin);
}

long double median(std::vector<long double> rates) {
    std::ranges::sort(rates);
    return std::midpoint(rates[(rates.size() - 1) / 2], rates[rates.size() / 2]);
}

struct Range {
    double low = 1, high = 0;

    void add(double value) {
        low = std::min(low, value);
        high = std::max(high, value);
    }

    long double weight(double value) const {
        return high > low ? (value - low) / (high - low) : 0;
    }
};
} // namespace

Features Features::from(const bms::Chart &chart) {
    if (chart.notes.empty() || chart.notes.size() > 1000000) {
        throw std::invalid_argument("Invalid rival chart size");
    }

    double heads = chart.notes.size();
    return {std::ranges::count(chart.notes, 7, &bms::Note::lane) / heads,
            std::ranges::count_if(chart.notes, [](const auto &n) { return n.end.has_value(); }) /
                heads};
}

Generation::Generation(const std::filesystem::path &path, std::vector<Level> tableLevels,
                       double fallback, std::vector<Bot> opponents)
    : levels(std::move(tableLevels)), provisional(fallback), bots(std::move(opponents)) {
    if (!(fallback >= 0 && fallback <= 100)) {
        throw std::invalid_argument("Invalid provisional percentage");
    }

    for (const auto &bot : bots) {
        for (double offset : {bot.base, bot.scratch, bot.ln}) {
            if (!(std::abs(offset) <= 100)) {
                throw std::invalid_argument("Invalid rival offset");
            }
        }
    }

    for (const auto &level : levels) {
        for (const auto &[id, f] : level) {
            for (double ratio : {f.scratch, f.ln}) {
                if (!(ratio >= 0 && ratio <= 1)) {
                    throw std::invalid_argument("Invalid rival chart ratio");
                }
            }
        }
    }

    history::visitCompetitive(path, [&](int64_t seq, const history::Record &r) {
        // Only unshifted survival gauges stop the judge on failure.
        if (r.lamp == scoring::Lamp::Failed &&
            (r.rules.starts_with("g30-") || r.rules.starts_with("g40-") ||
             r.rules.starts_with("g50-"))) {
            return;
        }

        auto maximum = 2 * std::accumulate(r.counts.begin(), r.counts.end() - 1, int64_t{});
        if (!maximum) {
            return;
        }

        auto add = [&](Sample &sample) {
            if (sample.rates.empty()) {
                sample.latest = seq;
            }

            if (sample.rates.size() < 5) {
                sample.rates.push_back(100.L * r.ex / maximum);
            }
        };
        add(exact[{r.chart, r.rules}]);
        add(category[{r.chart, family(r.rules)}]);
    });
}

Estimate Generation::targets(const std::string &hash, const bms::Chart &chart, int gauge, int shift,
                             int bottom) const {
    auto features = Features::from(chart);
    auto rules = chart.rules;
    auto maximum = 2 * rules.count(chart.notes);
    auto key = history::competitiveKey(rules, gauge, shift, bottom);
    auto group = family(key);
    Range scratch, ln;
    scratch.add(features.scratch);
    ln.add(features.ln);
    std::vector<const Sample *> peers;
    for (const auto &level : levels) {
        if (!level.contains(hash)) {
            continue;
        }

        for (const auto &[id, f] : level) {
            if (id == hash) {
                continue;
            }

            scratch.add(f.scratch);
            ln.add(f.ln);
            auto it = category.find({id, group});
            if (it != category.end()) {
                peers.push_back(&it->second);
            }
        }
        break;
    }

    std::ranges::sort(peers, std::greater{}, &Sample::latest);
    if (peers.size() > 20) {
        peers.resize(20);
    }

    std::vector<long double> votes;
    for (auto peer : peers) {
        votes.push_back(median(peer->rates));
    }

    auto own = exact.find({hash, key});
    long double base = votes.empty() ? provisional : median(votes);
    if (own != exact.end()) {
        const auto &rates = own->second.rates;
        base = std::lerp(base, median(rates), votes.empty() ? 1.L : rates.size() / 5.L);
    }
    Estimate result{double(base), votes.empty() && own == exact.end()};
    for (const auto &bot : bots) {
        auto rate = base + bot.base + bot.scratch * scratch.weight(features.scratch) +
                    bot.ln * ln.weight(features.ln);
        auto score = std::clamp(rate, 0.L, 100.L) * maximum / 100;
        result.targets.push_back({bot.name, int(std::floor(score + 0.5L + 1e-9L))});
    }

    return result;
}
} // namespace rivals

std::vector<history::Match> rivals::Generation::rotation(const std::string &id,
                                                         const bms::Chart &chart, int gauge,
                                                         int shift, int bottom) const {
    auto estimate = targets(id, chart, gauge, shift, bottom);
    std::vector<history::Match> lineup;
    for (size_t i = 0; i < bots.size(); ++i) {
        lineup.push_back(freeze(chart, i, estimate));
    }

    std::ranges::stable_sort(lineup, {}, &history::Match::target);
    return lineup;
}

history::Match rivals::Generation::match(const std::string &id, const bms::Chart &chart,
                                         size_t index, int gauge, int shift, int bottom) const {
    return freeze(chart, index, targets(id, chart, gauge, shift, bottom));
}

history::Match rivals::Generation::freeze(const bms::Chart &chart, size_t index,
                                          const Estimate &estimate) const {
    auto &bot = bots.at(index);
    return {bot.name, estimate.targets.at(index).ex,
            std::format("v1 baseline={} provisional={} fallback={} base={} "
                        "scratch={} ln={} maximum={}",
                        estimate.baseline, estimate.provisional, provisional, bot.base, bot.scratch,
                        bot.ln, 2 * bms::ChartRules(chart.rules).count(chart.notes))};
}
