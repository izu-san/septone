#include "preview_frame.hpp"
#include <algorithm>
#include <climits>
#include <cmath>
#include <lua.hpp>
#include <string_view>
#include <utility>

namespace skins {
namespace {
struct Record {
    lua_State *L;

    float number(const char *key) const {
        lua_getfield(L, 1, key);
        int ok;
        const auto n = lua_tonumberx(L, -1, &ok);
        if (!ok || !std::isfinite(n) || std::abs(n) > 1000000) {
            luaL_error(L, "invalid layout coordinate %s", key);
        }
        lua_pop(L, 1);
        return n;
    }

    lua_Integer integer(const char *key) const {
        lua_getfield(L, 1, key);
        if (!lua_isinteger(L, -1)) {
            luaL_error(L, "invalid integer for %s", key);
        }
        auto n = lua_tointeger(L, -1);
        lua_pop(L, 1);
        return n;
    }

    bool flag(const char *key) const {
        if (lua_getfield(L, 1, key) != LUA_TBOOLEAN) {
            luaL_error(L, "invalid boolean for %s", key);
        }
        bool value = lua_toboolean(L, -1);
        lua_pop(L, 1);
        return value;
    }

    void text(const char *key, std::string &out) const {
        lua_getfield(L, 1, key);
        const char *value = lua_tostring(L, -1);
        if (!value) {
            luaL_error(L, "invalid string for %s", key);
        }
        bool failed = false;
        try {
            out = value;
        } catch (...) {
            failed = true;
        }
        if (failed) {
            luaL_error(L, "cannot copy %s", key);
        }
        lua_pop(L, 1);
    }

    ElementKind kind() const {
        static constexpr std::pair<std::string_view, ElementKind> kinds[] = {
            {"drawable", ElementKind::Drawable},
            {"slider", ElementKind::Slider},
            {"density", ElementKind::Density},
            {"tempo", ElementKind::Tempo},
            {"emptyDensity", ElementKind::EmptyDensity},
            {"lane", ElementKind::Lane},
            {"laneCell", ElementKind::LaneCell},
            {"notes", ElementKind::Notes},
            {"timing", ElementKind::Timing},
            {"distribution", ElementKind::Distribution},
            {"gaugeGraph", ElementKind::GaugeGraph}};
        if (lua_getfield(L, 1, "kind") != LUA_TSTRING) {
            luaL_error(L, "expected element kind");
        }
        const std::string_view name = lua_tostring(L, -1);
        for (const auto &[key, kind] : kinds) {
            if (key == name) {
                lua_pop(L, 1);
                return kind;
            }
        }
        luaL_error(L, "unknown element kind %s", name.data());
        std::unreachable();
    }

    void payload(Element &item) const {
        item.kind = kind();
        switch (item.kind) {
        case ElementKind::Slider:
            item.sliderRange = number("sliderRange");
            item.sliderPosition = number("sliderPosition");
            break;
        case ElementKind::Timing:
        case ElementKind::GaugeGraph:
            text("graphColors", item.graphColors);
            break;
        case ElementKind::Distribution:
            item.distributionType = integer("distributionType");
            item.delayMs = number("delayMs");
            item.reverse = number("reverse") != 0;
            break;
        default:
            break;
        }
    }

    float channel(const char *key) const {
        return std::clamp(number(key), 0.f, 255.f);
    }

    static Uint8 rounded(float n) {
        return static_cast<Uint8>(std::lround(n));
    }

    void style(Element &item) const {
        auto &style = item.style;
        if (flag("styled")) {
            text("font", style.font);
            style.size = std::lround(number("size"));
            style.align = number("align");
            style.overflow = number("overflow");
            style.filter = flag("textFilter");
        }
        if (flag("separateBox")) {
            style.box = {number("textX"), number("textY"), number("textW"), number("textH")};
        } else {
            style.box = {item.x, item.y, item.w, item.h};
        }
        if (flag("relative")) {
            style.color = {rounded(channel("textR")), rounded(channel("textG")),
                           rounded(channel("textB")), rounded(channel("textA"))};
        } else {
            style.color = item.tint;
        }
    }

    void read(Element &item) const {
        payload(item);
        if (auto level = integer("levelId"); level >= 17 && level <= 19) {
            item.levelId = int(level);
            item.levelRange = number("levelRange");
            item.vertical = flag("vertical");
        }
        text("id", item.id);
        text("text", item.text);
        text("path", item.path);
        item.x = number("x");
        item.y = number("y");
        item.w = number("w");
        item.h = number("h");
        item.sx = number("sx");
        item.sy = number("sy");
        item.sw = number("sw");
        item.sh = number("sh");
        item.selected = flag("selected");
        item.fit = flag("fit");
        auto action = integer("action");
        item.action = action > 0 && action <= INT_MAX ? int(action) : 0;

        if (flag("transformed")) {
            item.angle = number("angle");
            item.center = number("center");
            item.blend = number("blend");
            item.filter = number("filter") != 0;
        }
        if (flag("clipped")) {
            item.clip = {number("clipX"), number("clipY"), number("clipW"), number("clipH")};
        }
        const auto r = channel("r"), g = channel("g"), b = channel("b"), a = channel("a");
        item.tint = {rounded(r), rounded(g), rounded(b), rounded(a)};
        item.vertex = SDL_Color{Uint8(r), Uint8(g), Uint8(b), Uint8(a)};
        style(item);
    }
};
} // namespace

int emitElement(lua_State *L, std::vector<Element> &pending) {
    // The host owns partial elements across Lua longjmp. Publish only after the full sample.
    Element *item = nullptr;
    try {
        item = &pending.emplace_back();
    } catch (...) {
    }
    if (!item) {
        return luaL_error(L, "cannot allocate selection layout");
    }
    Record{L}.read(*item);
    return 0;
}
} // namespace skins
