#include "preview_host.hpp"
#include "course.hpp"
#include "launch.hpp"
#include "preview.hpp"
#include "skins.hpp"
#include <algorithm>
#include <format>
#include <lua.hpp>
#include <stdexcept>
#include <sys/stat.h>
#include <utility>

namespace skins {
int previewScene(const std::filesystem::path &entry, std::optional<int> scene) {
    if (scene) {
        if (!std::ranges::contains(types, *scene)) {
            throw std::invalid_argument(
                std::format("{}: unknown scene {} (supported: 0, 5, 6, 7, 15)",
                            entry.filename().string(), *scene));
        }
        return *scene;
    }

    // Path-only previews predate profile selection. Preserve their conventional stage names.
    for (size_t i = 0; i < launch::stages.size(); ++i) {
        if (entry.filename() == std::filesystem::path(launch::stages[i]).filename()) {
            return types[i + 1];
        }
    }
    return types.front();
}

void CourseTitles::replace(std::vector<ConfirmedChart> songs) {
    cancel.request_stop();
    labels = {};
    queued = std::move(songs);
}

const CourseTitles::Labels &CourseTitles::poll() {
    if (pending.valid()) {
        if (pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            return labels;
        }

        auto result = pending.get();
        if (!cancel.stop_requested()) {
            labels = std::move(result);
        }
    }

    if (queued.empty()) {
        return labels;
    }

    cancel = std::stop_source{};
    pending = std::async(std::launch::async, load, std::exchange(queued, {}), cancel.get_token());
    return labels;
}

CourseTitles::Labels CourseTitles::load(std::vector<ConfirmedChart> songs, std::stop_token stop) {
    Labels names;
    for (size_t i = 0; i < std::min(songs.size(), names.size()) && !stop.stop_requested(); ++i) {
        const auto &song = songs[i];
        try {
            if (song.path.empty() ||
                !std::filesystem::is_regular_file(std::filesystem::symlink_status(song.path))) {
                continue;
            }
            auto source = bms::source(song.path);
            if (stop.stop_requested()) {
                break;
            }
            history::identity(source.bytes, song.digest);
            if (stop.stop_requested()) {
                break;
            }
            names[i] = SongDetails(source.decode(0, true), false).title;
        } catch (const std::exception &) {
            // Keep the snapshot fallback. Entry reports the specific error.
        }
    }
    return names;
}

namespace {
CourseTitles &titles(lua_State *L) {
    return *static_cast<CourseTitles *>(lua_touserdata(L, lua_upvalueindex(1)));
}

int pollTitles(lua_State *L) {
    try {
        const auto &names = titles(L).poll();
        for (size_t i = 0; i < names.size(); ++i) {
            if (!names[i].empty()) {
                lua_pushlstring(L, names[i].data(), names[i].size());
                lua_rawseti(L, 1, i + 1);
            }
        }
    } catch (const std::exception &) {
        // A worker startup failure leaves the snapshot labels intact.
    }
    return 0;
}

int pushCourse(lua_State *L) {
    auto &data = *static_cast<course::Description *>(lua_touserdata(L, 1));
    lua_newtable(L);
    for (const auto &rule : data.rules) {
        if (!rule.empty()) {
            lua_pushboolean(L, true);
            lua_setfield(L, -2, rule.c_str());
        }
    }
    int slot = 0;
    for (auto &song : data.songs) {
        lua_getfield(L, 2, song.digest.c_str());
        const bool known = lua_isstring(L, -1);
        lua_pop(L, 1);
        lua_createtable(L, 2, 0);
        lua_pushstring(L, song.digest.c_str());
        lua_rawseti(L, -2, 1);
        lua_pushstring(L, song.path.c_str());
        lua_rawseti(L, -2, 2);
        lua_rawseti(L, -2, ++slot);
        if (known) {
            song.path.clear();
        }
    }
    return 1;
}

int readCourse(lua_State *L) {
    titles(L).replace({});
    if (lua_isnil(L, 1)) {
        return 0;
    }
    size_t size{};
    const auto *text = luaL_checklstring(L, 1, &size);
    lua_pushcfunction(L, pushCourse);
    try {
        auto data = course::describe(std::string(text, size));
        if (!data) {
            return 0;
        }
        data->songs.resize(std::min(data->songs.size(), size_t{10}));

        // Protect Lua allocations while the decoded strings are owned here.
        lua_pushlightuserdata(L, &*data);
        lua_pushvalue(L, 2);
        if (lua_pcall(L, 2, 1, 0) == LUA_OK) {
            if (std::ranges::any_of(data->songs,
                                    [](const auto &song) { return !song.path.empty(); })) {
                titles(L).replace(std::move(data->songs));
            }
            return 1;
        }
    } catch (const std::exception &) {
        return 0;
    }
    return lua_error(L);
}
} // namespace

void pushPreview(lua_State *L, CourseTitles &worker) {
    luaL_checkstack(L, 22, "preview arguments");
    luaL_openlibs(L);
    if (luaL_loadbuffer(L, preview, sizeof(preview) - 1, "@preview.lua")) {
        lua_error(L);
    }

    lua_newtable(L);
    lua_pushlightuserdata(L, &worker);
    lua_pushcclosure(L, pollTitles, 1);
    lua_setfield(L, -2, "pollTitles");
    lua_pushlightuserdata(L, &worker);
    lua_pushcclosure(L, readCourse, 1);
    lua_setfield(L, -2, "course");
    for (const auto &module : modules) {
        lua_pushstring(L, module.source);
        lua_setfield(L, -2, module.name);
    }

    lua_pushcfunction(L, [](lua_State *state) {
        struct stat info;
        const char *path = luaL_checkstring(state, 1);
        lua_pushboolean(state, lstat(path, &info) == 0 && S_ISREG(info.st_mode));
        return 1;
    });
}
} // namespace skins
