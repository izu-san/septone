#pragma once
#include "settings.hpp"

// Call on the main thread with SDL video initialized.
class Selection;

namespace skins {
struct Set;
}
enum class Manage { None, Library, Skins };
int run_window(Selection *skin = nullptr, const char *root = nullptr,
               const std::filesystem::path &file = settings::profile(),
               Manage *manage = nullptr,
               const skins::Set *configured = nullptr);
