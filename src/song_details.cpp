#include "play.hpp"
#include "resolver.hpp"
#include "selection.hpp"
#include "video.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iconv.h>

namespace {
std::string label(const std::string &raw) {
    if (raw.size() > 4096 || raw.empty()) {
        return {};
    }

    for (auto charset : {"UTF-8", "CP932"}) {
        std::string buffer(raw.size() * 4, '\0');
        auto decoder = iconv_open("UTF-8", charset);
        if (decoder == (iconv_t)-1) {
            continue;
        }

        auto src = const_cast<char *>(raw.data()), dst = buffer.data();
        auto size = raw.size(), room = buffer.size();
        auto converted = iconv(decoder, &src, &size, &dst, &room);
        iconv_close(decoder);
        if (converted != size_t(-1)) {
            buffer.resize(buffer.size() - room);
            return buffer;
        }
    }

    return {};
}

int namedDifficulty(const std::string &raw) {
    auto name = assets::fold(raw);
    constexpr std::string_view labels[] = {"beginner", "normal", "hyper",
                                           "another",  "insane", "leggendaria"};
    for (int i = 0; i < 6; ++i) {
        if (name.contains(labels[i])) {
            return std::min(5, i + 1);
        }
    }

    return 0;
}
} // namespace

SongDetails::SongDetails(const bms::Chart &chart, bool graphs) {
    play::Timeline timeline(chart);
    level = chart.level;
    rank = std::clamp((chart.rules.rank - 10) / 25, 0, 4);
    title = label(chart.title);
    subtitle = label(chart.subtitle);
    chartDifficulty = chart.difficulty;
    artist = label(chart.artist);
    subartist = label(chart.subartist);
    genre = label(chart.genre);
    total = static_cast<int>(chart.rules.total);
    notes = static_cast<int>(timeline.judgments);
    difficulty = chart.difficulty;
    if (!difficulty) {
        difficulty = namedDifficulty(chart.subtitle);
    }

    if (!difficulty) {
        difficulty = namedDifficulty(chart.title);
    }

    if (!difficulty) {
        constexpr int thresholds[] = {250, 600, 1000, 2000};
        difficulty = 1 + std::ranges::count_if(thresholds, [&](int n) { return notes >= n; });
    }

    auto bpm = [](double value) { return static_cast<int>(std::min(value, 1e9)); };
    tempoChange = timeline.base[4] != timeline.base[2];
    minimum = bpm(timeline.base[4]);
    maximum = bpm(timeline.base[2]);
    mainBpm = bpm(timeline.base[3]);
    int64_t last = 0;
    for (const auto &note : timeline.notes) {
        if (note.startUs < 0 || note.endUs.value_or(note.startUs) < note.startUs) {
            throw std::runtime_error("Invalid chart time");
        }

        last = std::max(last, note.endUs.value_or(note.startUs));
    }
    seconds = static_cast<int>(std::min<int64_t>(last / 1000000, INT32_MAX));
    for (const auto &note : timeline.notes) {
        types[(note.lane == 7 ? 2 : 0) + note.endUs.has_value()] +=
            1 + (note.type != bms::Hold::LN);
    }

    if (!graphs || seconds > 3600 || timeline.notes.empty()) {
        return;
    }

    // The graph model has a one-second lead-in. Keep the indexed duration
    // for the song clock. Each occupied second of a hold contributes once.
    auto first = std::ranges::min_element(timeline.notes, {}, &scoring::Note::startUs)->startUs;
    auto margin = std::max<int64_t>(0, 1000000 - first);
    int columns = (last + margin) / 1000000 + 2;
    std::vector<std::array<int, 6>> counts(columns);
    std::vector<int> heads(columns);
    for (const auto &note : timeline.notes) {
        int start = (note.startUs + margin) / 1000000;
        int end = (note.endUs.value_or(note.startUs) + margin) / 1000000;
        int base = note.lane == 7 ? 0 : 3;
        ++heads.at(start);
        if (note.type != bms::Hold::LN) {
            ++heads.at(end);
        }
        ++counts.at(start)[base + (note.endUs ? 0 : 2)];
        for (int t = start + 1; t <= end; t++) {
            ++counts.at(t)[base + 1];
        }
    }
    int threshold = notes / columns / 4, included = 0, sum = 0;
    int border = total > 100 ? int(notes * (1. - 100. / total)) : 0;
    int begin = 0;
    std::vector<int> density(columns);
    for (int i = 0; i < columns; ++i) {
        if (border > 0 && (border -= heads[i]) <= 0) {
            begin = i;
        }

        for (int count : counts[i]) {
            density[i] += count;
        }
        peak = std::max(peak, density[i]);
        if (density[i] >= threshold) {
            ++included;
            sum += density[i];
        }
    }
    average = sum / std::max(1, included);
    int window = std::min(5, columns - begin - 1);
    for (int i = begin; i + window < columns; ++i) {
        int tail = 0;
        for (int j = 0; j < window; ++j) {
            tail += density[i + j];
        }
        ending = std::max(ending, tail / window);
    }
    int rows = peak <= 20 ? 20 : std::min(100, 10 * (peak / 10 + 1));
    auto graph = std::make_shared<skin::Sheet>(0u);
    graph->width = std::min(4096, columns * 5);
    graph->height = rows * 5;
    graph->pixels.resize(graph->width * graph->height);
    constexpr uint32_t colors[] = {0xff44ff44, 0xff228822, 0xffff4444,
                                   0xff4444ff, 0xff222288, 0xffcccccc};
    for (int x = 0; x < graph->width; x++) {
        int sourceX = x * columns * 5 / graph->width;
        auto column = counts[sourceX / 5];
        int category = 0;
        for (int y = 0; y < graph->height; y++) {
            if (y % 5 == 0) {
                while (category < 6 && !column[category]) {
                    ++category;
                }

                if (category < 6) {
                    --column[category];
                }
            }
            unsigned shade = static_cast<unsigned>(17.85 * (y / 50));
            uint32_t color = y < 50 ? 0xcc000000 : 0xff000000 | (shade << 16) | (shade << 8);
            if (sourceX % 50 == 0) {
                color = sourceX % 300 == 0 ? 0xff3f3f3f : 0xff1f1f1f;
            }

            if (category < 6 && sourceX % 5 != 4 && y % 5 != 4) {
                color = colors[category];
            }
            graph->pixels[(graph->height - 1 - y) * graph->width + x] = color;
        }
    }
    distribution = std::move(graph);

    // Sample the scroll timeline on a logarithmic scale, +/- three octaves.
    auto line = std::make_shared<TempoGraph>();
    line->duration = (last + margin) / 1000 + 1000;
    for (const auto &step : timeline.scroll) {
        if (step.timeUs < 0) {
            throw std::runtime_error("Negative tempo change");
        }

        if (step.timeUs > last) {
            break;
        }

        double value = step.bpm;
        double octaves = value > 0 ? std::clamp(std::log2(value / timeline.base[3]), -3., 3.) : -3.;
        uint32_t color = value == 0                  ? 0xffff00ff
                         : value == timeline.base[3] ? 0xff00ff00
                         : value == timeline.base[4] ? 0xff0000ff
                         : value == timeline.base[2] ? 0xffff0000
                                                     : 0xffffff00;
        line->steps.push_back(
            {step.timeUs == 0 ? 0 : (step.timeUs + margin) / 1000, (octaves + 3) / 6, color});
    }
    tempo = std::move(line);
}

skin::Sheet TempoGraph::raster(int width, int height) const {
    if (width < 1 || height < 2 || width > 4096 || height > 4096 || duration <= 0 ||
        duration > INT64_MAX / width) {
        throw std::invalid_argument("Invalid tempo graph dimensions");
    }

    for (const auto &step : steps) {
        if (step.ms < 0 || step.ms > duration || !(step.height >= 0 && step.height <= 1)) {
            throw std::invalid_argument("Invalid tempo graph step");
        }
    }
    skin::Sheet line(0u);
    line.width = width;
    line.height = height;
    line.pixels.resize(width * height);
    int previous = -1;
    for (size_t i = 0; i < steps.size(); ++i) {
        const auto &step = steps[i];
        int start = step.ms * width / duration;
        int end = i + 1 < steps.size() ? steps[i + 1].ms * width / duration : width;
        int y = height - 2 - static_cast<int>(step.height * (height - 2));
        if (previous >= 0) {
            for (int j = std::min(y, previous) + 2; j < std::max(y, previous); ++j) {
                for (int x = start; x < std::min(width, start + 2); ++x) {
                    line.pixels[j * width + x] = 0xff7f7f7f;
                }
            }
        }

        for (int j = y; j < y + 2; j++) {
            for (int x = start; x < std::min(end + 2, width); x++) {
                line.pixels[j * width + x] = step.color;
            }
        }
        previous = y;
    }

    return line;
}

void SongDetails::loadStage(const bms::Chart &decoded, const std::filesystem::path &dir) {
    stage.reset();
    if (decoded.stageFile.empty()) {
        return;
    }

    try {
        assets::Resolver assets{std::filesystem::canonical(dir)};
        auto file = assets.resolve(decoded.stageFile, {"", ".png", ".bmp", ".jpg", ".jpeg"});
        if (!file.empty()) {
            auto sheet = std::make_shared<skin::Sheet>(file.string(), 4096u * 4096u);
            if (!sheet->pixels.empty()) {
                stage = std::move(sheet);
            } else {
                stage = play::artwork(file);
            }
        }
    } catch (const std::runtime_error &) {
        // Optional artwork must never prevent launching a playable chart.
        std::fprintf(stderr, "Skipping unavailable stage artwork\n");
    }
}
