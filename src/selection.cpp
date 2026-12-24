#include "selection.hpp"
#include "lane_random.hpp"
#include "preview.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <lua.hpp>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {
bool inside(const fs::path &root, const fs::path &file) {
    auto relative = file.lexically_relative(root);
    return !relative.empty() && *relative.begin() != "..";
}

fs::path resolve(const fs::path &root, std::string name, bool image) {
    auto prefix = "skin/" + root.filename().string() + "/";
    if (name.starts_with(prefix)) {
        name.erase(0, prefix.size());
    }
    fs::path path(name);
    if (name.contains('\0') || path.is_absolute() || std::ranges::find(path, "..") != path.end()) {
        return {};
    }

    path = root / path;
    if (image && (path.filename() == "*" || path.filename() == "*.png")) {
        auto dir = fs::canonical(path.parent_path());
        if (!inside(root, dir)) {
            return {};
        }

        path.clear();
        for (const auto &child : fs::directory_iterator(dir)) {
            auto candidate = child.path();
            if ((candidate.extension() == ".png" || candidate.extension() == ".PNG") &&
                (path.empty() || candidate < path) && inside(root, fs::canonical(candidate)) &&
                child.is_regular_file()) {
                path = candidate;
            }
        }

        if (path.empty()) {
            return {};
        }
    }

    auto file = fs::canonical(path);
    if (!inside(root, file) || !fs::is_regular_file(file)) {
        return {};
    }

    return file;
}

float coordinate(lua_State *L, int index) {
    double n = luaL_checknumber(L, index);
    if (!std::isfinite(n) || std::abs(n) > 1000000) {
        luaL_error(L, "invalid layout coordinate");
    }

    return static_cast<float>(n);
}
} // namespace

struct Selection::Script {
    fs::path root, resolved;
    std::vector<std::string> gameSheets;
    std::vector<Element> pending;
    std::optional<bms::LaneRandom> decorations;

    skins::Header *header{};
    const skins::Values *values{};
    std::string answer;
    std::map<std::string, std::string> files;

    void field(int kind, const char *name, const char *path, const char *label) {
        auto &fields = header->fields;
        if (kind == 0) {
            auto &f = fields.back();
            f.choices.emplace_back(path);
            f.labels[path] = label;
            return;
        }

        if (fields.size() > 4096) {
            throw std::runtime_error("Too many skin fields");
        }

        auto &f = fields.emplace_back();
        f.label = name;
        f.key = "option:" + std::string(name);
        if (kind == 1) {
            return;
        }

        if (kind == 2) {
            f.key = "file:" + std::string(path);
            f.choices.emplace_back("");
            f.labels[""] = "Auto";
            fs::path pattern(path);
            auto dir = pattern.parent_path();
            auto base = root;
            if (root.filename() == "decide" && pattern == "../customize/decide_bg/*.png") {
                base = root.parent_path();
                dir = "customize/decide_bg";
            }

            if (dir.is_absolute() || std::ranges::find(dir, "..") != dir.end() ||
                (pattern.filename() != "*.png" && pattern.filename() != "*") ||
                !fs::is_directory(base / dir) || !inside(base, fs::canonical(base / dir))) {
                fields.pop_back();
                answer.clear();
                return;
            }

            for (auto &item : fs::directory_iterator(base / dir)) {
                auto p = item.path();
                if ((p.extension() == ".png" || p.extension() == ".PNG") &&
                    fs::is_regular_file(item.symlink_status())) {
                    f.choices.push_back(p.filename().string());
                }
            }

            std::ranges::sort(f.choices);
        } else if (kind == 3) {
            f.label = std::string(path) + "   " + name;
            f.key = "offset:" + std::string(path) + ":" + name;
            f.value = "0";
        }
        choose(f);
        if (kind == 2 && !answer.empty()) {
            files[path] = answer;
            if (root.filename() == "decide" &&
                std::string_view(path) == "../customize/decide_bg/*.png") {
                files["../customize/decide_bg/" + answer] = answer;
            }

            auto p = root / fs::path(path).parent_path() / answer;
            if (!skin::Sheet(p.string()).width) {
                throw std::runtime_error("Broken skin image");
            }
        }
    }

    void choose(skins::Field &f) {
        if (!f.choices.empty()) {
            f.value = f.choices.front();
        }

        if (values && values->contains(f.key)) {
            f.value = values->at(f.key);
            if (f.choices.empty()) {
                auto n = std::stoi(f.value);
                if (n < -999 || n > 999 || std::to_string(n) != f.value) {
                    throw std::runtime_error("Invalid offset");
                }
            } else if (std::ranges::find(f.choices, f.value) == f.choices.end()) {
                throw std::runtime_error("Missing skin choice");
            }
        }
        answer = f.value;
    }

    static int configure(lua_State *L) {
        auto &s = self(L);
        if (!s.header) {
            return luaL_error(L, "Skin configuration closed");
        }

        static constexpr const char *operations[] = {"item",   "property", "file",  "offset",
                                                     "choose", "type",     "begin", nullptr};
        int kind = luaL_checkoption(L, 1, nullptr, operations);
        if (kind == 6) {
            lua_sethook(
                L,
                [](lua_State *state, lua_Debug *) { luaL_error(state, "Skin instruction limit"); },
                LUA_MASKCOUNT, 20000000);
            return 0;
        }

        const char *name = luaL_optstring(L, 2, ""), *path = luaL_optstring(L, 3, ""),
                   *label = luaL_optstring(L, 4, "");
        bool failed = false;
        try {
            if (kind == 4) {
                s.choose(s.header->fields.back());
            } else if (kind == 5) {
                s.header->type = std::stoi(name);
            } else {
                s.field(kind, name, path, label);
            }
        } catch (...) {
            failed = true;
        }

        if (failed) {
            return luaL_error(L, "Invalid skin field: %s", name);
        }

        if (s.answer.empty()) {
            return 0;
        }

        lua_pushstring(L, s.answer.c_str());
        return 1;
    }

    static int randomDecoration(lua_State *L) {
        int count = lua_gettop(L);
        if (!count) {
            lua_pushnumber(L, self(L).decorations->fraction());
            return 1;
        }

        auto low = count == 1 ? 1 : luaL_checkinteger(L, 1);
        auto high = luaL_checkinteger(L, count);
        if (low < INT_MIN || high > INT_MAX || high < low || high - low >= INT_MAX) {
            return luaL_error(L, "Invalid decoration range");
        }

        lua_pushinteger(L, low + self(L).decorations->bounded(int(high - low + 1)));
        return 1;
    }

    std::unique_ptr<lua_State, decltype(&lua_close)> vm{luaL_newstate(), lua_close};

    static Script &self(lua_State *L) {
        return *static_cast<Script *>(lua_touserdata(L, lua_upvalueindex(1)));
    }

    // Complete owning C++ operations before calling any throwing Lua API.
    static int lookup(lua_State *L) {
        auto &host = self(L);
        size_t length;
        const char *name = luaL_checklstring(L, 1, &length);
        bool image = lua_toboolean(L, 2);
        try {
            std::string path(name, length);
            if (image && host.files.contains(path)) {
                auto selected = (fs::path(path).parent_path() / host.files.at(path)).string();
                if (host.root.filename() == "decide" &&
                    path.starts_with("../customize/decide_bg/")) {
                    host.resolved = resolve(host.root.parent_path(), selected.substr(3), false);
                } else {
                    host.resolved = resolve(host.root, selected, false);
                }
            } else if (lua_toboolean(L, 3) && path.starts_with("../_font/") &&
                       path.ends_with(".fnt") &&
                       (host.root.filename() == "play" || host.root.filename() == "result")) {
                auto fonts = host.root.parent_path() / "_font";
                if (fs::canonical(fonts) != fonts) {
                    return 0;
                }

                host.resolved = resolve(fonts, path.substr(9), false);
            } else if (image && host.root.filename() == "decide" &&
                       path == "../customize/decide_bg/*.png") {
                host.resolved = resolve(host.root.parent_path(), path.substr(3), true);
            } else {
                host.resolved = resolve(host.root, path, image);
            }

            if (lua_toboolean(L, 4) && !host.resolved.empty()) {
                host.gameSheets.push_back(host.resolved.string());
            }
        } catch (...) {
            return 0;
        }

        if (host.resolved.empty()) {
            return 0;
        }

        lua_pushstring(L, host.resolved.c_str());
        return 1;
    }

    static int observe(lua_State *L) {
        auto &skin = *static_cast<Selection *>(lua_touserdata(L, lua_upvalueindex(1)));
        auto id = luaL_checkstring(L, 1), value = luaL_checkstring(L, 2),
             path = luaL_checkstring(L, 3);
        std::array<float, 4> box;
        std::array<int, 4> rgba;
        for (int i = 0; i < 4; i++) {
            box[i] = coordinate(L, 4 + i);
            rgba[i] = std::lround(std::clamp(coordinate(L, 8 + i), 0.f, 255.f));
        }
        float cells[256];
        auto n = lua_rawlen(L, 12);
        if (!n || n > 256 || n % 4) {
            return luaL_error(L, "invalid dispatch cells");
        }

        for (size_t i = 0; i < n; ++i) {
            lua_rawgeti(L, 12, i + 1);
            cells[i] = coordinate(L, -1);
            lua_pop(L, 1);
        }

        try {
            skin.trace->push_back({id, value, path, box, rgba, {cells, cells + n}});
            return 0;
        } catch (...) {
        }

        return luaL_error(L, "cannot record destination");
    }

    static int emit(lua_State *L) {
        auto &host = self(L);
        const char *id = luaL_checkstring(L, 1);
        const char *text = luaL_checkstring(L, 6);
        const char *path = luaL_checkstring(L, 7);
        float x = coordinate(L, 2), y = coordinate(L, 3), w = coordinate(L, 4),
              h = coordinate(L, 5);
        float sx = coordinate(L, 8), sy = coordinate(L, 9), sw = coordinate(L, 10),
              sh = coordinate(L, 11);
        bool selected = lua_toboolean(L, 12);
        int align = coordinate(L, 13);
        const char *font = luaL_checkstring(L, 14);
        int size = std::lround(coordinate(L, 15)), overflow = coordinate(L, 16);
        SDL_FRect box{coordinate(L, 17), coordinate(L, 18), coordinate(L, 19), coordinate(L, 20)};
        auto channel = [L](int i) {
            return static_cast<Uint8>(std::lround(std::clamp(coordinate(L, i), 0.f, 255.f)));
        };
        SDL_Color color{channel(21), channel(22), channel(23), channel(24)};
        int angle = coordinate(L, 26), center = coordinate(L, 27), blend = coordinate(L, 28);
        bool filter = coordinate(L, 29) != 0;
        SDL_FRect clip{coordinate(L, 30), coordinate(L, 31), coordinate(L, 32), coordinate(L, 33)};
        SDL_Color tint{channel(34), channel(35), channel(36), channel(37)};
        auto packed = [L](int i) {
            return static_cast<Uint8>(std::clamp(coordinate(L, i), 0.f, 255.f));
        };
        SDL_Color vertex{packed(34), packed(35), packed(36), packed(37)};
        int graph = lua_tointeger(L, 38);
        bool fit = lua_toboolean(L, 39);
        float range = coordinate(L, 40), position = coordinate(L, 41);
        bool textFilter = lua_toboolean(L, 25);
        auto action = lua_tointeger(L, 42);
        try {
            host.pending.push_back({id,
                                    x,
                                    y,
                                    w,
                                    h,
                                    text,
                                    path,
                                    sx,
                                    sy,
                                    sw,
                                    sh,
                                    selected,
                                    {font, size, align, overflow, color, box, textFilter},
                                    angle,
                                    center,
                                    blend,
                                    filter,
                                    clip,
                                    tint,
                                    vertex,
                                    graph,
                                    fit,
                                    range,
                                    position,
                                    action > 0 && action <= INT_MAX ? int(action) : 0});
            return 0;
        } catch (...) {
        }

        return luaL_error(L, "cannot allocate selection layout");
    }

    static int setup(lua_State *L) {
        luaL_openlibs(L);
        if (luaL_loadbuffer(L, preview, sizeof(preview) - 1, "@preview.lua")) {
            return lua_error(L);
        }

        lua_pushvalue(L, 1);
        lua_pushvalue(L, 2);
        lua_pushcclosure(L, lookup, 1);
        lua_pushvalue(L, 2);
        lua_pushcclosure(L, emit, 1);
        lua_pushvalue(L, 3);
        lua_pushcfunction(L, [](lua_State *state) {
            struct stat info;
            const char *path = luaL_checkstring(state, 1);
            lua_pushboolean(state, lstat(path, &info) == 0 && S_ISREG(info.st_mode));
            return 1;
        });
        for (int i = 4; i <= 10; ++i) {
            lua_pushvalue(L, i);
        }

        auto script = static_cast<Script *>(lua_touserdata(L, 2));
        if (script->decorations) {
            lua_pushvalue(L, 2);
            lua_pushcclosure(L, randomDecoration, 1);
        } else {
            lua_pushnil(L);
        }
        lua_pushvalue(L, 11);
        lua_pushvalue(L, 12);
        if (script->header) {
            lua_pushvalue(L, 2);
            lua_pushcclosure(L, configure, 1);
        } else {
            lua_pushnil(L);
        }
        lua_pushvalue(L, 13);
        lua_pushvalue(L, 14);
        lua_call(L, 18, 1);
        return 1;
    }

    void check(int status) {
        if (status == LUA_OK) {
            return;
        }

        const char *message =
            lua_type(vm.get(), -1) == LUA_TSTRING ? lua_tostring(vm.get(), -1) : nullptr;
        std::runtime_error error(message ? message : "Lua selection failed");
        lua_pop(vm.get(), 1);
        throw error;
    }
};

const std::vector<std::string> &Selection::gameSheets() const {
    return script->gameSheets;
}

Selection::Selection(const fs::path &entry, const fs::path &tables, ResultScores scores,
                     SelectionStart start)
    : tableFile(tables), catalog(std::move(start.catalog)), utcEpoch(start.utcEpoch),
      containerPaths(std::move(start.containerPaths)), script(std::make_unique<Script>()),
      cursorFile(tables.string() + ".cursor") {
    auto *L = script->vm.get();
    if (!L) {
        throw std::bad_alloc();
    }

    if (start.decorationSeed) {
        script->decorations.emplace(*start.decorationSeed);
    }
    script->root = fs::canonical(fs::absolute(entry).parent_path());
    lua_pushcfunction(L, Script::setup);
    lua_pushstring(L, entry.filename().c_str());
    lua_pushlightuserdata(L, script.get());
    lua_pushstring(L, tables.c_str());
    lua_pushinteger(L, scores.ex);
    lua_pushinteger(L, scores.bp);
    lua_pushinteger(L, scores.bestEx);
    lua_pushinteger(L, scores.bestBp);
    if (start.barMovedUs < 0 || start.barMovedUs > start.us || start.folderDepth > 2 ||
        (start.folderDepth && tables.empty())) {
        throw std::invalid_argument("invalid initial selection state");
    }

    lua_pushinteger(L, start.folderDepth);
    lua_pushinteger(L, start.barMovedUs);
    lua_pushinteger(L, scores.breaks);
    lua_pushinteger(L, scores.bestCombo);
    script->header = start.header;
    script->values = start.values;
    lua_pushinteger(L, start.expectedType);
    lua_pushboolean(L, start.inspect);
    lua_pushboolean(L, !catalog.empty());
    script->check(lua_pcall(L, 14, 1, 0));
    script->header = nullptr;
    script->values = nullptr;
    if (start.inspect) {
        return;
    }

    if (!start.deferFirstSample) {
        sample({.us = start.us});
    }
    lua_sethook(L, nullptr, 0, 0);
}

Selection::~Selection() = default;

void Selection::move(int step) {
    update(step, "move");
}

void Selection::open() {
    update(0, "open");
    if (selectedChart || !selectedCourse.empty()) {
        save();
    }
}

void Selection::save() const {
    if (cursor.empty()) {
        return;
    }

    auto temp = cursorFile.string() + ".XXXXXX";
    int fd = mkstemp(temp.data());
    if (fd >= 0) {
        const auto bytes = write(fd, cursor.data(), cursor.size());
        bool synced = bytes == static_cast<ssize_t>(cursor.size()) && fsync(fd) == 0;
        if (close(fd) == 0 && synced && rename(temp.c_str(), cursorFile.c_str()) == 0) {
            return;
        }

        unlink(temp.c_str());
    }

    std::fprintf(stderr, "Cannot save cursor to %s\n", cursorFile.c_str());
}

void Selection::back() {
    update(0, "back");
}

void Selection::panel(int number, const settings::LaneView &options, bool visible) {
    view = options;
    bga = visible;
    update(0, "panel", number);
}

std::string Selection::tableLabel() const {
    // The cursor starts with table and level, separated by tabs.
    auto split = cursor.find('\t');
    if (!row || split == std::string::npos) {
        return {};
    }

    return cursor.substr(split + 1, cursor.find('\t', split + 1) - split - 1) +
           cursor.substr(0, split);
}

void Selection::resume(settings::LaneView options, bool visible) {
    epoch = std::chrono::steady_clock::now();
    frame = {};
    view = options;
    bga = visible;
    update(0, "resume", 0, 0, 0, false, true);
}

void Selection::sample(SkinFrame next, int panel, settings::LaneView options, bool visible,
                       int step, Navigation navigation) {
    if (next.us < 0) {
        throw std::invalid_argument("negative skin time");
    }

    frame = next;
    view = options;
    bga = visible;
    update(step,
           navigation == Navigation::Open   ? "open"
           : navigation == Navigation::Back ? "back"
                                            : "sample",
           panel, 0, 0, false, true);
}

int Selection::click(float x, float y, bool right) {
    update(0, "click", activePanel, x, y, right);
    return event;
}

void Selection::update(int step, const char *action, int panel, float x, float y, bool right,
                       bool sampled) {
    activePanel = panel;
    if (!sampled && std::string_view(action) != "click") {
        frame.us = std::chrono::duration_cast<std::chrono::microseconds>(
                       std::chrono::steady_clock::now() - epoch)
                       .count();
    }

    auto *L = script->vm.get();
    script->pending.clear();
    if (trace) {
        trace->clear();
    }
    lua_pushcfunction(L, [](lua_State *L) {
        const auto &skin = *static_cast<Selection *>(lua_touserdata(L, 2));
        const auto &v = skin.view;
        const auto &f = skin.frame;
        lua_pushvalue(L, 1);
        lua_createtable(L, 0, 36);
        if (skin.trace) {
            lua_pushvalue(L, 2);
            lua_pushcclosure(L, Script::observe, 1);
            lua_setfield(L, -2, "observe");
        }

        auto number = [L](const char *name, lua_Number n) {
            lua_pushnumber(L, n);
            lua_setfield(L, -2, name);
        };
        auto integer = [L](const char *name, lua_Integer n) {
            lua_pushinteger(L, n);
            lua_setfield(L, -2, name);
        };
        auto flag = [L](const char *name, bool value) {
            lua_pushboolean(L, value);
            lua_setfield(L, -2, name);
        };
        lua_newtable(L);
        for (const auto &path : skin.containerPaths) {
            flag(path.c_str(), true);
        }
        lua_setfield(L, -2, "containers");
        lua_newtable(L);
        for (const auto &summary : skin.summaries) {
            lua_newtable(L);
            integer("lamp", summary.lamp);
            flag("available", summary.available);
            flag("holds", summary.holds);
            integer("difficulty", summary.difficulty);
            integer("level", summary.level);
            lua_pushstring(L, summary.row.digest.c_str());
            lua_setfield(L, -2, "digest");
            lua_setfield(L, -2, summary.row.path.c_str());
        }
        lua_setfield(L, -2, "bars");
        if (skin.pointer) {
            number("mouseX", skin.pointer->x);
            number("mouseY", skin.pointer->y);
        }

        auto indexed = [L](int id, int n) {
            lua_pushinteger(L, n);
            lua_rawseti(L, -2, id);
        };
        auto seconds = f.us / 1000000;
        std::tm calendar{};
        if (skin.utcEpoch) {
            if (*skin.utcEpoch > std::numeric_limits<std::time_t>::max() - seconds) {
                return luaL_error(L, "invalid calendar time");
            }

            auto now = *skin.utcEpoch + seconds;
            gmtime_r(&now, &calendar);
        } else {
            auto now = std::time(nullptr);
            localtime_r(&now, &calendar);
        }
        indexed(21, calendar.tm_year + 1900);
        indexed(22, calendar.tm_mon + 1);
        indexed(23, calendar.tm_mday);
        indexed(24, calendar.tm_hour);
        indexed(25, calendar.tm_min);
        indexed(26, calendar.tm_sec);
        indexed(27, seconds / 3600);
        indexed(28, seconds / 60 % 60);
        indexed(29, seconds % 60);
        if (skin.totals) {
            integer("playtime", skin.totals->seconds);
            integer("totalPlays", skin.totals->plays);
            integer("totalClears", skin.totals->clears);
            integer("totalNotes", skin.totals->notes);
        }

        auto pushScore = [&](const SongRecord &record, const std::optional<SongDetails> &details) {
            // Match the EX ceiling enforced by history::read.
            if (record.ex >= 0 && record.ex <= 2000000 && details && details->notes > 0) {
                // ScoreDataProperty rounds each operation to Java float before
                // truncation.
                float rate = float(record.ex) / (2.f * details->notes);
                integer("rateWhole", int64_t(rate * 100));
                integer("rateFraction", int64_t(rate * 10000) % 100);
                int rank = 0;
                while (rank < 7 && rate < float(24 - 3 * rank) / 27) {
                    ++rank;
                }
                integer("scoreRank", rank);
            }
            integer("recordCombo", record.combo);
            integer("early", record.early);
            integer("late", record.late);
            integer("empty", record.counts[5]);
            integer("plays", record.plays);
            integer("clears", record.clears);
            integer("lamp", record.lamp);
            integer("best", record.ex);
            integer("minimum", record.bp);
            for (int i = 0; i < 5; i++) {
                lua_pushinteger(L, record.counts[i]);
                lua_rawseti(L, -2, 80 + i);
            }
        };
        auto pushDetails = [&](const SongDetails &details) {
            lua_newtable(L);
            lua_pushstring(L, details.title.c_str());
            lua_setfield(L, -2, "title");
            lua_pushstring(L, details.subtitle.c_str());
            lua_setfield(L, -2, "subtitle");
            lua_pushstring(L, details.tableLabel.c_str());
            lua_setfield(L, -2, "tableLabel");
            integer("chartDifficulty", details.chartDifficulty);
            lua_pushstring(L, details.artist.c_str());
            lua_setfield(L, -2, "artist");
            lua_pushstring(L, details.subartist.c_str());
            lua_setfield(L, -2, "subartist");
            lua_pushstring(L, details.genre.c_str());
            lua_setfield(L, -2, "genre");
            integer("rank", details.rank);
            integer("level", details.level);
            integer("difficulty", details.difficulty);
            flag("holds", details.types[1] || details.types[3]);
            flag("stage", bool(details.stage));
            if (details.stage) {
                integer("stageWidth", details.stage->width);
                integer("stageHeight", details.stage->height);
            }
            indexed(74, details.notes);
            indexed(90, details.maximum);
            indexed(91, details.minimum);
            indexed(92, details.mainBpm);
            for (int i = 0; i < 4; i++) {
                indexed(350 + i, details.types[i]);
            }
            indexed(360, details.peak);
            indexed(362, details.ending);
            indexed(364, details.average);
            indexed(368, details.total);
            indexed(1163, details.seconds / 60);
            indexed(1164, details.seconds % 60);
        };
        lua_newtable(L);
        int id = 0;
        for (const auto &entry : skin.catalog) {
            if (entry.details) {
                pushDetails(*entry.details);
            } else {
                lua_newtable(L);
            }
            flag("missing", !entry.details);
            pushScore(entry.score, entry.details);
            flag("fresh", entry.fresh);
            lua_rawseti(L, -2, ++id);
        }
        lua_setfield(L, -2, "catalog");
        if (skin.record.details) {
            pushDetails(*skin.record.details);
            lua_setfield(L, -2, "chart");
        }
        pushScore(skin.record, skin.record.details);
        integer("generation", skin.generation);
        integer("panel", skin.activePanel);
        integer("mode", v.mode);
        integer("duration", f.laneDuration >= 0 ? f.laneDuration : v.duration);
        flag("sudden", v.sudden);
        flag("lifted", v.lifted);
        flag("bga", skin.bga);
        integer("gauge", v.gauge);
        integer("shift", v.shift);
        integer("bottom", v.bottom);
        integer("fix", v.fix);
        integer("assist", v.assist);
        integer("offset", v.offset);
        flag("autoTiming", v.autoTiming);
        flag("autoBga", v.autoBga);
        integer("speed", v.speed);
        integer("liftAmount", v.effectiveLift());
        integer("coverAmount", v.effectiveCover());
        integer("storedCover", v.cover);
        integer("us", f.us);
        integer("inputStart", f.inputStart);
        flag("retained", f.retained && bool(skin.record.details));
        integer("fade", f.fade);
        integer("ready", f.ready);
        integer("play", f.play);
        flag("playing", f.playing());
        integer("rankTarget", skin.target.rank);
        if (f.notes > 0 && skin.target.rank != ScoreTarget::maximum) {
            integer("rankScore", skin.target.score(2LL * f.notes));
        }
        flag("rivalsAvailable", skin.rivalsAvailable);
        if (!skin.rivalName.empty()) {
            lua_pushstring(L, skin.rivalName.c_str());
            lua_setfield(L, -2, "selectedRival");
        }

        if (skin.rival) {
            lua_pushstring(L, skin.rival->name.c_str());
            lua_setfield(L, -2, "opponent");
            integer("target", skin.rival->target);
            integer("comparison", skin.rivalBest);
        }
        integer("ex", f.ex);
        integer("combo", f.combo);
        integer("maxCombo", f.maxCombo);
        integer("notes", f.notes);
        integer("gaugeType", f.gaugeType);
        number("level", f.gauge);
        flag("clear", f.clear);
        integer("lampNow", f.lamp);
        integer("lampBefore", f.bestLamp);
        integer("bpm", f.bpm);
        integer("remaining", f.remaining);
        integer("grade", f.grade);
        integer("judgment", f.judgment);
        integer("early", f.early);
        integer("late", f.late);
        flag("unsaved", f.unsaved);
        flag("failed", f.failed);
        flag("scratch", f.scratch);
        flag("adjusting", f.adjusting);
        auto series = [&](const char *name, const auto &values) {
            lua_newtable(L);
            int i = 0;
            for (auto value : values) {
                lua_pushinteger(L, value);
                lua_rawseti(L, -2, ++i);
            }
            lua_setfield(L, -2, name);
        };
        number("progress", f.progress);
        const auto &stats = f.statistics;
        flag("restarted", f.restarted);
        flag("autoplay", f.autoplay);
        flag("playback", f.playback);
        integer("slots", f.slots | skin.record.slots);
        integer("saved", f.saved);
        integer("selectedSlot", skin.record.selectedSlot);
        if (f.notes > 0) {
            int64_t remaining = f.notes;
            for (int i = 0; i < 5; ++i) {
                remaining -= f.counts[i];
            }

            auto total = stats.absoluteUs + std::max<int64_t>(0, remaining) * 1000000;
            integer("meanDuration", total / f.notes / 10);
        }

        if (stats.samples > 0) {
            double mean = double(stats.sumMs) / stats.samples;
            double variance = double(stats.squaresMs) / stats.samples - mean * mean;
            integer("meanTiming", int(mean * 100));
            integer("deviation", int(std::sqrt(std::max(0., variance)) * 100));
        }
        integer("effectiveSpeed", f.speed);
        integer("rhythm", f.rhythm);
        integer("ended", f.ended);
        flag("fast", f.fast);
        series("fastCounts", f.fastCounts);
        integer("maximum", f.maximum);
        integer("fullCombo", f.fullCombo);
        series("layout", f.layout);
        series("holds", f.holds);
        series("counts", f.counts);
        series("bombs", f.bombs);
        series("presses", f.presses);
        series("releases", f.releases);
        for (int i = 3; i <= 7; ++i) {
            lua_pushvalue(L, i);
        }
        lua_call(L, 6, 21);
        return 21;
    });
    lua_pushvalue(L, 1);
    lua_pushlightuserdata(L, this);
    lua_pushinteger(L, step);
    lua_pushstring(L, action);
    lua_pushnumber(L, x);
    lua_pushnumber(L, y);
    lua_pushinteger(L, right ? -1 : 1);
    script->check(lua_pcall(L, 7, 21, 0));
    neighbors.clear();
    if (lua_istable(L, 19)) {
        auto length = lua_rawlen(L, 19);
        for (size_t i = 1; i < length && i < 128; i += 2) {
            lua_rawgeti(L, 19, i);
            lua_rawgeti(L, 19, i + 1);
            if (lua_type(L, -2) == LUA_TSTRING && lua_type(L, -1) == LUA_TSTRING) {
                neighbors.emplace_back(lua_tostring(L, -2), lua_tostring(L, -1));
            }
            lua_pop(L, 2);
        }
    }
    event = lua_tointeger(L, 18);
    depth = lua_tointeger(L, 21);
    directory = lua_toboolean(L, 17);
    timing = {lua_tointeger(L, 10), lua_tointeger(L, 11), lua_tointeger(L, 12),
              lua_tointeger(L, 13), lua_tointeger(L, 14), lua_tointeger(L, 15),
              lua_tointeger(L, 16)};
    double width = lua_tonumber(L, 2), height = lua_tonumber(L, 3);
    if (!(width >= 1 && width <= 65536 && height >= 1 && height <= 65536)) {
        throw std::runtime_error("invalid skin dimensions");
    }

    w = width;
    h = height;
    current = lua_tostring(L, 4);
    cursor = lua_isnil(L, 5) ? "" : lua_tostring(L, 5);
    std::optional<ConfirmedChart> nextRow;
    if (lua_isstring(L, 8) && lua_isstring(L, 9)) {
        nextRow.emplace(lua_tostring(L, 8), lua_tostring(L, 9));
    }

    if (row != nextRow) {
        record = {};
    }
    row = std::move(nextRow);
    auto ordinal = lua_tointeger(L, 20);
    if (ordinal > 0 && static_cast<size_t>(ordinal) <= catalog.size()) {
        displayed = catalog[ordinal - 1].details;
    } else {
        displayed = record.details;
    }
    courseId = lua_isstring(L, 9) ? lua_tostring(L, 9) : "";
    selectedCourse = lua_type(L, 22) == LUA_TSTRING ? lua_tostring(L, 22) : "";
    selectedChart.reset();
    if (!lua_isnil(L, 6)) {
        selectedChart.emplace(lua_tostring(L, 6), lua_tostring(L, 7));
    }
    lua_settop(L, 1);
    elements.swap(script->pending);
}

bool Selection::visible(const std::string &id) const {
    return std::ranges::any_of(elements, [&](const auto &item) { return item.id == id; });
}
