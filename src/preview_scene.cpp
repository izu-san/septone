#include "skins.hpp"
#include "launch.hpp"
#include <algorithm>
#include <format>
#include <stdexcept>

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
} // namespace skins
