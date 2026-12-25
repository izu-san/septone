#include "rival_menu.hpp"
#include "play.hpp"
#include "storage.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <format>
#include <fstream>
#include <set>
#include <sstream>

namespace rivals {
namespace fs = std::filesystem;

namespace {
constexpr size_t rosterLimit = 4096;
constexpr std::string_view names[]{"Pulse", "Spin", "Hold", "Nova", "Beat", "Wave", "Echo", "Flux"};

struct TableRow {
    std::string table, level, digest, path;
};

std::optional<TableRow> tableRow(const std::string &line) {
    std::istringstream fields(line);
    std::string table, level, title, digest, hex;
    if (!std::getline(fields, table, '\t') || !std::getline(fields, level, '\t') ||
        !std::getline(fields, title, '\t') || !std::getline(fields, digest, '\t') ||
        !std::getline(fields, hex) || !hex.starts_with("table:")) {
        return std::nullopt;
    }

    hex.erase(0, 6);
    if (hex.empty() || hex.size() % 2 || hex.size() > 8190) {
        return std::nullopt;
    }

    std::string path;
    for (size_t i = 0; i < hex.size(); i += 2) {
        unsigned byte{};
        auto end = hex.data() + i + 2;
        if (std::from_chars(end - 2, end, byte, 16).ptr != end || !byte) {
            throw std::runtime_error("Invalid rival path");
        }

        path += char(byte);
    }

    return TableRow{std::move(table), std::move(level), std::move(digest), std::move(path)};
}

// Preserve first occurrence order even for non-contiguous TSV groups.
std::vector<Level> scan(const fs::path &tables, const ScanGate &gate) {
    if (tables.empty()) {
        return {};
    }

    std::ifstream in(tables);
    if (!in || fs::file_size(tables) > 64 * 1024 * 1024) {
        throw std::runtime_error("Cannot read rival tables");
    }

    std::map<std::string, size_t> indices;
    std::vector<Level> levels;
    std::map<std::pair<std::string, std::string>, std::pair<std::string, Features>> cache;
    std::string line;
    while (gate.admit() && std::getline(in, line)) {
        auto row = tableRow(line);
        if (!row) {
            continue;
        }

        const auto &[table, level, digest, path] = *row;
        auto [index, added] = indices.emplace(table + "\t" + level, levels.size());
        if (added) {
            levels.emplace_back();
        }

        auto [it, fresh] = cache.try_emplace({path, digest});
        if (fresh) {
            try {
                if (!fs::path(path).is_absolute() ||
                    !fs::is_regular_file(fs::symlink_status(path))) {
                    continue;
                }

                auto source = bms::source(path);
                auto id = history::identity(source.bytes, digest);
                it->second = {id, Features::from(source.decode(0, true))};
            } catch (const std::exception &) {
                continue;
            }
        }

        auto &[id, features] = it->second;
        if (!id.empty()) {
            levels[index->second].emplace(id, features);
        }
    }

    if (in.bad()) {
        throw std::runtime_error("Incomplete rival tables");
    }

    return levels;
}
} // namespace

Menu::Menu(fs::path db, fs::path t)
    : database(std::move(db)), file(database.parent_path() / "rivals.conf"), tables(std::move(t)) {
    try {
        original = storage::snapshot(file, rosterLimit);
        if (original) {
            std::istringstream input(*original);
            Config c;
            input >> c.fallback;
            std::set<std::string> unique;
            c.bots.clear();
            while (input >> std::ws && !input.eof()) {
                if (c.bots.size() == 3) {
                    throw std::runtime_error("Too many opponents");
                }

                auto &b = c.bots.emplace_back();
                input >> b.name >> b.base >> b.scratch >> b.ln;
                if (!input || b.base != std::trunc(b.base) || b.scratch != std::trunc(b.scratch) ||
                    b.ln != std::trunc(b.ln) || !std::ranges::contains(names, b.name) ||
                    !unique.insert(b.name).second) {
                    throw std::runtime_error("Invalid opponent");
                }
            }

            if (c.bots.empty() || input.bad()) {
                throw std::runtime_error("Missing opponent");
            }
            // Validate the entire roster before publishing the edited settings.
            static_cast<void>(Generation({}, {}, c.fallback, c.bots));
            draft = active = c;
        }
    } catch (const std::exception &e) {
        std::fprintf(stderr, "Rival profile: %s\n", e.what());
        invalidFile = true;
    }
    start(false);
}

void Menu::start(bool save) {
    if (worker.valid()) {
        return;
    }

    try {
        saving = save && !invalidFile;
        building = saving ? draft : active;
        Generation captured(database, {}, building.fallback, building.bots);
        worker = std::async(std::launch::async,
                            [g = std::move(captured), t = tables, &gate = gate]() mutable {
                                g.levels = scan(t, gate);
                                return std::move(g);
                            });
    } catch (const std::exception &e) {
        std::fprintf(stderr, "Rival refresh: %s\n", e.what());
        problem = Problem::Refresh;
    }
}

void Menu::saveRoster() {
    auto data = std::format("{}\n", building.fallback);
    for (const auto &b : building.bots) {
        data += std::format("{} {} {} {}\n", b.name, b.base, b.scratch, b.ln);
    }

    fs::create_directories(file.parent_path());
    storage::replace(file, data, [&] {
        if (storage::snapshot(file, rosterLimit) != original) {
            throw std::runtime_error("Rival profile changed");
        }
    });
    original = std::move(data);
}

void Menu::poll() {
    if (!worker.valid() || worker.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        return;
    }

    try {
        row.reset();
        auto ready = std::make_shared<Generation>(worker.get());
        if (saving) {
            try {
                saveRoster();
            } catch (const std::exception &) {
                problem = Problem::Save;
                return;
            }
        }

        generation = std::move(ready);
        active = std::move(building);
        problem = invalidFile ? Problem::Invalid : Problem::None;
    } catch (const std::exception &e) {
        std::fprintf(stderr, "Rival refresh: %s\n", e.what());
        problem = Problem::Refresh;
    }
}

void Menu::resume() {
    gate.resume();
    writes.retry(database);
    retryAfterRead = writes.pending() && lookup.valid();
    row.reset();
}

prism::Notices Menu::notices() const {
    using enum prism::Severity;
    prism::Notices result;
    if (writes.retryable()) {
        result.add(Error, "Unsaved matches lost on quit. F9 retries and may save edits.");
    }
    if (writes.conflicted()) {
        result.add(Error, "Match ID conflict. Conflicting results cannot be saved.");
    }
    if (problem == Problem::Refresh) {
        result.add(Warning, worker.valid()        ? "Retrying rival refresh."
                            : writes.conflicted() ? "Rival refresh blocked by match conflict."
                                                  : "Rival refresh failed. F9 retries.");
    } else if (problem == Problem::Save) {
        result.add(Error, "rivals.conf not saved. Check file, note edits and restart.");
    } else if (problem == Problem::Invalid) {
        result.add(Warning, "Invalid rivals.conf. Fix it and restart. Using defaults.");
    }

    return result;
}

bool Menu::overlay(std::string &title, history::Lines &body) const {
    body = editing ? lines : history::Lines{};
    title = editing ? heading : "";
    return !body[0].empty();
}

void Menu::select(int direction) {
    if (!generation) {
        return;
    }

    int count = int(active.bots.size()) + 2;
    choice = (choice + 1 + direction + count) % count - 1;
    editing = false;
    row.reset();
}

void Menu::press(int key, bool reverse) {
    if (key == 9) {
        resume();
        if (!writes.pending()) {
            start(enabled());
        }

        return;
    }

    if (choice < 0 || rotating()) {
        return;
    }

    row.reset();
    int step = reverse ? -1 : 1;
    if (key == 7) {
        field = editing ? (field + step + 5) % 5 : 0;
        editing = true;
    }

    if (!editing || key != 8) {
        return;
    }

    auto &b = draft.bots[choice];
    if (field == 0) {
        int i = std::ranges::find(names, b.name) - names;
        do {
            i = (i + step + 8) % 8;
        } while (std::ranges::contains(draft.bots, names[i], &Bot::name));
        b.name = names[i];
    } else if (field == 4) {
        draft.fallback = std::clamp(draft.fallback + step, 0, 100);
    } else {
        auto &value = field == 1 ? b.base : field == 2 ? b.scratch : b.ln;
        value = std::clamp(value + step, -100., 100.);
    }
}

std::vector<history::Match> Menu::confirm(ScoreTarget target, const std::string &id,
                                          const bms::Chart &chart,
                                          const settings::LaneView &v) const {
    if (choice < 0 || target.rank != ScoreTarget::rival) {
        return {};
    }

    if (!generation) {
        throw std::runtime_error("Rivals unavailable");
    }

    if (play::Timeline(chart, v.assist).assisted(v.mode, v.assist)) {
        return {};
    }

    if (rotating()) {
        return generation->rotation(id, chart, v.gauge, v.shift, v.bottom);
    }

    return {generation->match(id, chart, choice, v.gauge, v.shift, v.bottom)};
}

Menu::Comparison Menu::compare(std::shared_ptr<const Generation> generation, fs::path database,
                               ConfirmedChart row, settings::LaneView v, int choice) {
    Comparison data;
    try {
        if (!fs::is_regular_file(fs::symlink_status(row.path))) {
            throw std::runtime_error("Invalid chart path");
        }

        auto source = bms::source(row.path);
        auto hash = history::identity(source.bytes, row.digest);
        try {
            data.previous = history::lastMatch(database, hash);
        } catch (const std::exception &) {
            data.previous = "Unavailable";
        }

        if (!generation) {
            data.targets = "Rival targets unavailable";
            return data;
        }

        auto chart = source.decode(0, true);
        if (play::Timeline(chart, v.assist).assisted(v.mode, v.assist)) {
            data.targets = "Assist enabled. No match.";
            return data;
        }

        auto rules = chart.rules;
        rules.count(chart.notes);
        auto estimate = generation->targets(hash, chart, v.gauge, v.shift, v.bottom);
        if (choice == int(estimate.targets.size())) {
            auto lowest = std::ranges::min_element(estimate.targets, {}, &Target::ex);
            if (lowest == estimate.targets.end()) {
                return data;
            }

            choice = int(lowest - estimate.targets.begin());
        }
        data.match = generation->freeze(chart, choice, estimate);
        data.targets = estimate.label();
        auto best = history::bestFor(database, hash,
                                     history::competitiveKey(rules, v.gauge, v.shift, v.bottom));
        data.best = best.value_or(-1);
        data.gap = best ? std::format("Best EX (all branches) {}   Gap {:+}", *best,
                                      *best - data.match->target)
                        : "No best under these rules";
    } catch (const std::exception &e) {
        std::fprintf(stderr, "Rival: %s\n", e.what());
        data.gap = "Chart or history unavailable";
    }

    return data;
}

void Menu::update(Selection &skin, const settings::LaneView &v) {
    poll();
    skin.rivalsAvailable = bool(generation);
    skin.rivalName = rotating() ? "ROTATE" : enabled() ? active.bots[choice].name : "";
    if (!enabled() && skin.target.rank == ScoreTarget::rival) {
        skin.target = {};
    }

    auto &highlight = skin.highlighted();
    if (!row || row != highlight || v != view) {
        stale = lookup.valid();
        requested = false;
        row = highlight;
        view = v;
        skin.rival.reset();
        skin.rivalBest = -1;
        lines = {};
        heading.clear();
        if (enabled()) {
            if (!rotating()) {
                auto &b = draft.bots[choice];
                constexpr const char *labels[] = {"Name", "Base", "Scratch", "LN", "Fallback"};
                heading = "F7 Field   F8 Change   Shift Reverse   ";
                if (!invalidFile && !worker.valid() && !writes.pending()) {
                    heading += "F9 Save all   ";
                }
                heading += "Esc Close";
                lines[0] =
                    std::format("{}   Base {:+}   Scratch {:+}   LN {:+}   Fallback {}%   > {}{}",
                                b.name, b.base, b.scratch, b.ln, draft.fallback, labels[field],
                                draft == active ? "" : " (pending)");
            }
            lines[1] = row ? "Reading chart..." : "Select a chart";
            lines[3] = worker.valid() ? "Loading rivals... F9 after scan." : "";
            requested = row.has_value();
        }
    }

    if (lookup.valid() && lookup.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        auto result = lookup.get();
        if (retryAfterRead) {
            retryAfterRead = false;
            writes.retry(database);
            row.reset();
            return;
        }

        if (!stale) {
            skin.rival = std::move(result.match);
            skin.rivalBest = result.best;
            lines[1] = std::move(result.targets);
            lines[2] = std::move(result.gap);
            if (!result.previous.empty()) {
                if (!lines[3].empty()) {
                    lines[3] += "   ";
                }
                lines[3] += "Last match   " + result.previous;
            }
        }
    }

    if (requested && !lookup.valid()) {
        requested = stale = false;
        try {
            lookup =
                std::async(std::launch::async, compare, generation, database, *row, view, choice);
        } catch (const std::exception &) {
            lines[1] = "Cannot start chart read. F9 retry.";
        }
    }
}
} // namespace rivals
