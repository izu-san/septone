#pragma once
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace storage {
std::filesystem::path configHome();
std::filesystem::path dataHome();

// Only absence returns nullopt. Errors and oversized profiles block saving.
using Snapshot = std::optional<std::string>;
Snapshot snapshot(const std::filesystem::path &, size_t limit);

// For trusted directories. Throw from check to cancel before rename.
// Existing files must not change concurrently during the final check and rename.
void replace(const std::filesystem::path &, std::string_view,
             const std::function<void()> &check = {});
}
