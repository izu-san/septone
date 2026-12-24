#pragma once
#include "selection.hpp"
#include <array>
#include <cstdint>

struct lua_State;

namespace skins {
// Borrows strings from the plain result table until Selection pops it.
struct PreviewFrame {
    float width{}, height{};
    const char *title{}, *cursor = "", *course = "";
    const char *rowPath{}, *rowDigest{}, *selectedPath{}, *selectedDigest{};
    std::array<const char *, 128> neighbors{};
    int neighborCount{}, event{}, depth{};
    int64_t ordinal{};
    bool directory{};
    SkinTiming timing;
};

// Run inside lua_pcall with the result at the top of the stack.
PreviewFrame readFrame(lua_State *, bool selection);
int emitElement(lua_State *, std::vector<Element> &);
} // namespace skins
