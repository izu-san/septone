#include "preview_host.hpp"
#include "launch.hpp"
#include "preview.hpp"
#include "skins.hpp"
#include <algorithm>
#include <format>
#include <lua.hpp>
#include <stdexcept>
#include <sys/stat.h>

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

void pushPreview(lua_State *L) {
    luaL_checkstack(L, 22, "preview arguments");
    luaL_openlibs(L);
    if (luaL_loadbuffer(L, preview, sizeof(preview) - 1, "@preview.lua")) {
        lua_error(L);
    }

    lua_newtable(L);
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
