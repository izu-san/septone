#include "chart_query.hpp"
#include "menu_records.hpp"
#include "resolver.hpp"
#include <algorithm>
#include <lua.hpp>
#include <stdexcept>

namespace {
bool accepts(int choice, bool value) {
    return !choice || (choice == 1) == value;
}

struct Key {
    int index;
    int64_t number{};
    std::string word;
    bool unknown{};
};

Key key(int mode, int index, const std::string &title, const SongRecord &record) {
    Key result{index};
    const auto &details = record.details;
    switch (mode) {
    case ChartQuery::Name:
        result.word = assets::fold(title);
        break;
    case ChartQuery::Artist:
        if (details) {
            result.word = assets::fold(details->artist);
        }
        result.unknown = result.word.empty();
        break;
    case ChartQuery::Bpm:
        result.number = details ? details->mainBpm : -1;
        break;
    case ChartQuery::Length:
        result.number = details ? details->seconds : -1;
        break;
    case ChartQuery::Level:
        result.number = details ? details->level : -1;
        break;
    case ChartQuery::Lamp:
        result.number = record.lamp ? record.lamp : -1;
        break;
    case ChartQuery::Score:
        result.number = record.ex;
        break;
    case ChartQuery::Miss:
        result.number = record.bp;
        break;
    }
    result.unknown |= result.number < 0;
    return result;
}

int collect(lua_State *L) {
    auto &view = *static_cast<QueryView *>(lua_touserdata(L, lua_upvalueindex(1)));
    auto title = luaL_checkstring(L, 1);
    auto path = luaL_optstring(L, 2, "");
    auto digest = luaL_checkstring(L, 3);
    try {
        view.rows.push_back({title, {path, digest}});
        return 0;
    } catch (...) {
    }
    return luaL_error(L, "Cannot collect chart list");
}
}

bool ChartQuery::matches(const std::string &title, const SongRecord &row) const {
    const int record = fields[Record];
    if (record &&
        (!row.historyKnown || (record == 1 && row.plays) ||
         (record == 2 && (!row.plays || row.clears)) || (record >= 3 && row.lamp != record - 2))) {
        return false;
    }
    const auto needle = assets::fold(text);
    const bool found = needle.empty() || assets::fold(title).contains(needle);
    if (!row.details) {
        return found && !fields[Scratch] && !fields[Holds] && !fields[Tempo];
    }

    const auto &d = *row.details;
    if (!accepts(fields[Scratch], d.types[2] || d.types[3]) ||
        !accepts(fields[Holds], d.types[1] || d.types[3]) ||
        !accepts(fields[Tempo], d.tempoChange)) {
        return false;
    }

    return found || assets::fold(d.title + " " + d.subtitle).contains(needle) ||
           assets::fold(d.artist + " " + d.subartist).contains(needle);
}

ChartQuery::Result ChartQuery::run(const std::vector<ChartEntry> &rows, std::stop_token stop,
                                   const std::filesystem::path &database,
                                   std::vector<SongRecord> reuse, bool remember) const {
    Result result;
    std::vector<Key> keys;
    const auto mode = fields[Order];
    const bool needsData = fields[Record] || fields[Scratch] || fields[Holds] || fields[Tempo] ||
                           !text.empty() || (mode != Name && mode != Source);
    const bool cached = reuse.size() == rows.size();
    // Bound memory even for snapshots containing up to 200,000 rows.
    if (cached) {
        result.records = std::move(reuse);
    } else if (remember && needsData && rows.size() <= 512) {
        result.records.resize(rows.size());
    }

    int index = 0;
    for (const auto &[title, chart] : rows) {
        if (stop.stop_requested()) {
            return {};
        }
        SongRecord temporary;
        auto &row = result.records.empty() ? temporary : result.records[index];
        ++index;
        if (!cached && needsData && !chart.path.empty()) {
            row = MenuRecords::load(chart, database, false);
        }
        if (row.historyError && (fields[Record] || (mode >= Lamp && mode <= Miss))) {
            throw std::runtime_error("Score history unavailable");
        }
        if (!matches(title, row)) {
            if ((fields[Record] && !row.historyKnown) ||
                (!row.details &&
                 (fields[Scratch] || fields[Holds] || fields[Tempo] || !text.empty()))) {
                ++result.unknown;
            }
            continue;
        }
        keys.push_back(key(mode, index, title, row));
    }
    if (mode != Source) {
        std::ranges::stable_sort(keys, [mode](const Key &a, const Key &b) {
            if (a.unknown != b.unknown) {
                return !a.unknown;
            }
            if (a.number != b.number) {
                return mode == Score ? a.number > b.number : a.number < b.number;
            }
            return a.word < b.word;
        });
    }
    for (const auto &k : keys) {
        result.indices.push_back(k.index);
    }
    return result;
}

namespace {
bool consumeFilter(ChartQuery &query, std::string_view token) {
    constexpr std::array records{"#unplayed",    "#uncleared", "#failed",  "#assist",
                                 "#lightassist", "#easy",      "#normal",  "#hard",
                                 "#exhard",      "#fc",        "#perfect", "#max"};
    const auto name = assets::fold(std::string(token));
    auto it = std::ranges::find(records, name);
    if (it != records.end()) {
        query.fields[ChartQuery::Record] = 1 + int(it - records.begin());
        return true;
    }
    constexpr std::array features{"#scratch", "#noscratch", "#ln",
                                  "#noln",    "#bpmchange", "#nobpmchange"};
    auto feature = std::ranges::find(features, name);
    if (feature == features.end()) {
        return false;
    }
    const int index = int(feature - features.begin());
    query.fields[ChartQuery::Scratch + index / 2] = 1 + index % 2;
    return true;
}
}

ChartQuery ChartQuery::parse(std::string_view input, int sort) {
    ChartQuery result;
    result.fields[Order] = sort;
    while (!input.empty()) {
        const auto token = input.substr(0, input.find(' '));
        if (token.starts_with("\\")) {
            ChartQuery ignored;
            if (token.starts_with("\\\\") || consumeFilter(ignored, token.substr(1))) {
                input.remove_prefix(1);
            }
            break;
        }
        if (!token.empty() && !consumeFilter(result, token)) {
            break;
        }
        input.remove_prefix(token.size());
        auto start = input.find_first_not_of(' ');
        input.remove_prefix(start == input.npos ? input.size() : start);
    }
    result.text = input;
    return result;
}

void pushQueryView(lua_State *L, QueryView *query, const std::vector<std::string> &paths) {
    lua_newtable(L);
    for (const auto &path : paths) {
        lua_pushboolean(L, true);
        lua_setfield(L, -2, path.c_str());
    }
    lua_setfield(L, -2, "containers");
    if (!query) {
        return;
    }
    auto &view = *query;
    if (view.capture) {
        lua_pushlightuserdata(L, &view);
        lua_pushcclosure(L, collect, 1);
        lua_setfield(L, -2, "collect");
    }
    if (!view.order.empty()) {
        lua_createtable(L, int(view.order.size()), 0);
        int i = 0;
        for (int n : view.order) {
            lua_pushinteger(L, n);
            lua_rawseti(L, -2, ++i);
        }
        lua_setfield(L, -2, "order");
    }
    lua_pushstring(L, view.text.c_str());
    lua_setfield(L, -2, "search");
    lua_pushinteger(L, view.sort);
    lua_setfield(L, -2, "sort");
}
