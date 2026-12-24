#pragma once
#include <filesystem>
#include <optional>

struct lua_State;

namespace skins {
int previewScene(const std::filesystem::path &, std::optional<int>);
// Push the bootstrap and its private module table and file predicate inside a protected Lua call.
void pushPreview(lua_State *);
} // namespace skins
