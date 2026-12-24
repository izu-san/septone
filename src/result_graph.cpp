#include "result_graph.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <numeric>

namespace play {
namespace {
skin::Sheet raster(int w, int h) {
    skin::Sheet image(0);
    image.width = w;
    image.height = h;
    image.pixels.assign(w * h, 0);
    return image;
}

skin::Sheet timing(const Timeline &t, const Snapshot &s, std::string_view color) {
    unsigned bar = 0;
    if (color.size() < 6 ||
        std::from_chars(color.data(), color.data() + 6, bar, 16).ec != std::errc{}) {
        bar = 0xff00;
    }

    std::array<int, 301> bins{};
    int height = 10;
    for (auto &event : *s.judgments) {
        auto offset = event.offsetUs / 1000;
        if (event.grade >= scoring::Grade::Miss || std::abs(offset) > 150) {
            continue;
        }

        int count = ++bins[150 + offset];
        if (count > height) {
            height = 10 * (count / 10 + 1);
        }
    }
    height = std::min(height, 4096);
    auto image = raster(301, height);
    const auto &stats = s.skin.statistics;
    double mean = double(stats.sumMs) / std::max<int64_t>(1, stats.samples);
    int center = std::floor(mean + .5);
    int dev = std::lround(std::sqrt(
        std::max(0., double(stats.squaresMs) / std::max<int64_t>(1, stats.samples) - mean * mean)));
    for (int x = 0; x <= 300; ++x) {
        int ms = x - 150, d = std::abs(ms) * 100, rank = t.rules.rank;
        unsigned band = d <= 20 * rank                     ? 0x88
                        : d <= 60 * rank                   ? 0x8800
                        : d <= 150 * rank                  ? 0x888800
                        : d <= (ms > 0 ? 220 : 280) * rank ? 0x880000
                                                           : 0;
        for (int y = 0; y < height; ++y) {
            unsigned rgb = x % 10 == 0 && y < 2 ? band / 4 * 3 : band;
            if (stats.samples && (ms == center || std::abs(ms - center) == dev)) {
                rgb = 0xffffff;
            }

            if (x && x < 300 && y >= height - bins[x]) {
                rgb = bar;
            }
            image.pixels[y * 301 + x] = 0xff000000 | rgb;
        }
    }

    return image;
}

skin::Sheet distribution(const Timeline &t, const Snapshot &s, int type, bool reverse) {
    constexpr unsigned palette[][10] = {
        {0x44ff44, 0x228822, 0xff4444, 0x4444ff, 0x222288, 0xcccccc},
        {0x555555, 0x0088ff, 0x00ff88, 0xffff00, 0xff8800, 0xff0000},
        {0x555555, 0x44ff44, 0x0088ff, 0x0066cc, 0x004488, 0x002244, 0xff8800, 0xcc6600, 0x884400,
         0x442200}};
    if (t.notes.empty() || t.finishUs > 3610000000LL) {
        return skin::Sheet(0);
    }

    auto margin = std::max<int64_t>(0, 1000000 - t.notes.front().startUs);
    auto second = [&](int64_t us) { return int((us + margin) / 1000000); };
    int last = 0;
    for (auto &n : t.notes) {
        last = std::max(last, second(n.endUs.value_or(n.startUs)));
    }

    std::vector<std::array<int, 10>> columns(last + (type == 0 ? 2 : 1));
    if (type == 0) {
        for (auto &n : t.notes) {
            int x = second(n.startUs), base = n.lane == 7 ? 0 : 3;
            ++columns[x][base + (n.endUs ? 0 : 2)];
            if (n.endUs) {
                for (int i = x + 1; i <= second(*n.endUs); ++i) {
                    ++columns[i][base + 1];
                }
            }
        }
    } else {
        std::vector<std::array<int, 2>> categories(t.notes.size());
        for (auto &event : *s.judgments) {
            if (event.grade == scoring::Grade::Empty) {
                continue;
            }

            int index = int(event.grade) + 1;
            if (type == 2 && index > 1 && event.offsetUs < 0) {
                index += 4;
            }
            categories.at(event.note)[event.tail] = index;
        }

        for (size_t i = 0; i < t.notes.size(); ++i) {
            ++columns[second(t.notes[i].startUs)][categories[i][0]];
            if (t.notes[i].type != bms::Hold::LN) {
                ++columns[second(*t.notes[i].endUs)][categories[i][1]];
            }
        }
    }
    int rows = 20;
    for (auto &col : columns) {
        int sum = std::accumulate(col.begin(), col.end(), 0);
        if (sum > rows) {
            rows = std::min(100, (sum / 10 + 1) * 10);
        }
    }

    auto image = raster(5 * columns.size(), 5 * rows);
    for (size_t x = 0; x < columns.size(); ++x) {
        int y = 0;
        for (int i = 0; i < 10; ++i) {
            int k = reverse ? 9 - i : i;
            int stop = std::min(image.height, y + 5 * columns[x][k]);
            for (; y < stop; ++y) {
                std::fill_n(image.pixels.begin() + (image.height - 1 - y) * image.width + x * 5, 4,
                            0xff000000 | palette[type][k]);
            }
        }
    }

    return image;
}
} // namespace

void ResultGraphs::draw(const skin::Target &target, Element e, const Timeline &t,
                        const Snapshot &s) {
    int type = e.kind == ElementKind::Timing ? -1 : e.distributionType;
    if (type < -1 || type > 2) {
        return;
    }

    bool reverse = e.reverse;
    int key = type < 0 ? -1 : 2 * type + reverse;
    if (type < 0 && e.graphColors != timingColor) {
        timingColor = e.graphColors;
        sheets.erase(key);
    }

    if (!sheets.contains(key)) {
        sheets.emplace(key,
                       type < 0 ? timing(t, s, e.graphColors) : distribution(t, s, type, reverse));
    }

    auto &image = sheets.at(key);
    if (type >= 0 && e.delayMs > 0) {
        float fraction = std::clamp(s.skin.us / (1000.f * e.delayMs), 0.f, 1.f);
        e.w *= fraction;
        e.sw = int(image.width * fraction);
        if (!e.sw) {
            return;
        }
    }
    target.draw(image, e);
}

void ResultGraphs::gauge(const skin::Target &target, Element e, const Snapshot &s) {
    int active = s.graph;
    float w = e.w * target.scaleX, h = e.h * target.scaleY;
    if (active < 0 || active >= 6 || w < 1 || h < 3 || w > 4096 || h > 4096 || !s.levels) {
        return;
    }

    int width = int(w), height = int(h);
    if (active != gaugeType || e.graphColors != gaugeColors || width != background.width ||
        height != background.height) {
        std::array<unsigned, 24> colors{};
        std::string_view rest = e.graphColors;
        for (auto &color : colors) {
            auto token = rest.substr(0, rest.find(','));
            if (token.size() != 6 ||
                std::from_chars(token.data(), token.data() + 6, color, 16).ec != std::errc{}) {
                return;
            }

            color |= 0xff000000;
            rest.remove_prefix(std::min(rest.size(), token.size() + 1));
        }

        auto palette = colors.data() + 4 * active;
        gaugeColors = e.graphColors;
        gaugeType = active;
        background = raster(width, height);
        line = raster(width, height);
        float border = active == 0 ? .6f : active < 3 ? .8f : 0.f;
        int split = h * border;
        for (int y = 0; y < height; ++y) {
            std::fill_n(background.pixels.begin() + (height - 1 - y) * width, width,
                        palette[y < split ? 3 : 1]);
        }

        auto stroke = [&](int x, int right, int bottom, int top) {
            for (int y = bottom; y < std::min(height, top); ++y) {
                std::fill_n(line.pixels.begin() + (height - 1 - y) * width + x,
                            std::min(width, right) - x, palette[y < int((h - 2) * border) ? 2 : 0]);
            }
        };
        // The reference samples the gauge every half-second, including the
        // lead-in and the end margin. Its step changes at the left edge.
        auto &levels = *s.levels;
        int x = 0, last = 0;
        for (size_t i = 0; i < levels.size(); ++i) {
            int y = std::clamp(int(levels[i][active] / 100 * (h - 2)), 0, height - 2);
            int right = int(w * i / levels.size());
            if (i) {
                stroke(x, x + 2, std::min(last, y), std::max(last, y) + 2);
                stroke(x, right, y, y + 2);
            }
            last = y;
            x = right;
        }
        stroke(x, width, last, last + 2);
    }
    target.draw(background, e);
    e.sw = int(w * std::clamp(s.skin.us / 1500000.f, 0.f, 1.f));
    e.w = e.sw / target.scaleX;
    if (e.sw > 0) {
        target.draw(line, e);
    }
}
} // namespace play
