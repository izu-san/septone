#include "preview_frame.hpp"
#include <algorithm>
#include <climits>
#include <lua.hpp>
#include <string_view>
#include <type_traits>

namespace skins {
namespace {
static_assert(std::is_trivially_destructible_v<PreviewFrame>);

struct Fields {
    lua_State *L;
    int table;
    const char *names[16]{};
    int count{};

    int get(const char *name) {
        if (count == 16) {
            luaL_error(L, "too many preview fields at %s", name);
        }
        names[count++] = name;
        lua_pushstring(L, name);
        return lua_rawget(L, table);
    }

    void checkKeys() const {
        lua_pushnil(L);
        while (lua_next(L, table)) {
            if (lua_type(L, -2) != LUA_TSTRING) {
                luaL_error(L, "expected a named preview field");
            }
            size_t length;
            const char *key = lua_tolstring(L, -2, &length);
            if (std::find(names, names + count, std::string_view(key, length)) == names + count) {
                luaL_error(L, "unknown preview field %s", key);
            }
            lua_pop(L, 1);
        }
    }

    const char *text(const char *name, bool required = false) {
        int type = get(name);
        if (type != LUA_TSTRING && (required || type != LUA_TNIL)) {
            luaL_error(L, "expected string for %s", name);
        }
        const char *value = lua_tostring(L, -1);
        lua_pop(L, 1);
        return value;
    }

    float dimension(const char *name) {
        if (get(name) != LUA_TNUMBER) {
            luaL_error(L, "expected number for %s", name);
        }
        double value = lua_tonumber(L, -1);
        if (!(value >= 1 && value <= 65536)) {
            luaL_error(L, "invalid skin dimension %s", name);
        }
        lua_pop(L, 1);
        return value;
    }

    int64_t integer(const char *name, int64_t min, int64_t max, bool optional = false) {
        int type = get(name);
        auto value = lua_tointeger(L, -1);
        if (!(optional && type == LUA_TNIL) &&
            (!lua_isinteger(L, -1) || value < min || value > max)) {
            luaL_error(L, "invalid integer for %s", name);
        }
        lua_pop(L, 1);
        return value;
    }

    void neighbors(PreviewFrame &frame) {
        if (get("neighbors") != LUA_TTABLE) {
            luaL_error(L, "expected table for neighbors");
        }
        lua_pushnil(L);
        while (lua_next(L, -2)) {
            auto index = lua_tointeger(L, -2);
            if (!lua_isinteger(L, -2) || index < 1 || index > 128 ||
                lua_type(L, -1) != LUA_TSTRING) {
                luaL_error(L, "invalid neighbors entry");
            }
            frame.neighbors[index - 1] = lua_tostring(L, -1);
            ++frame.neighborCount;
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
        if (frame.neighborCount % 2 ||
            std::find(frame.neighbors.begin(), frame.neighbors.begin() + frame.neighborCount,
                      nullptr) != frame.neighbors.begin() + frame.neighborCount) {
            luaL_error(L, "expected dense path/digest pairs in neighbors");
        }
    }

    void navigation(PreviewFrame &frame) {
        if (get("directory") != LUA_TBOOLEAN) {
            luaL_error(L, "expected boolean for directory");
        }
        frame.directory = lua_toboolean(L, -1);
        lua_pop(L, 1);
        frame.event = integer("event", INT_MIN, INT_MAX);
        frame.depth = integer("depth", 0, 2);
        frame.ordinal = integer("ordinal", INT64_MIN, INT64_MAX, true);
        frame.cursor = text("cursor");
        frame.course = text("course");
        frame.rowPath = text("rowPath");
        frame.rowDigest = text("rowDigest", frame.rowPath != nullptr);
        frame.selectedPath = text("selectedPath");
        frame.selectedDigest = text("selectedDigest", frame.selectedPath != nullptr);
        neighbors(frame);
    }

    SkinTiming timing() {
        constexpr int64_t limit = INT_MAX * 1000LL;
        return {.input = integer("input", 0, limit),
                .scene = integer("scene", 0, limit),
                .fade = integer("fade", 0, limit),
                .load = integer("load", 0, 2 * limit),
                .play = integer("play", 0, limit),
                .close = integer("close", 0, limit),
                .margin = integer("margin", 0, limit)};
    }
};
} // namespace

PreviewFrame readFrame(lua_State *L, bool selection) {
    if (!lua_istable(L, -1)) {
        luaL_error(L, "expected preview result table");
    }
    Fields fields{L, lua_gettop(L)};
    PreviewFrame frame;
    frame.width = fields.dimension("width");
    frame.height = fields.dimension("height");
    frame.title = fields.text("title", true);
    if (selection) {
        fields.navigation(frame);
    } else {
        frame.timing = fields.timing();
    }
    fields.checkKeys();
    return frame;
}
} // namespace skins
