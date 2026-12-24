#pragma once
#include "settings.hpp"

// Call on the main thread with SDL video initialized.
class Selection;

namespace play {
class ScoreSaves;
}

namespace skins {
struct Set;
}
enum class Manage { None, Library, Skins };
int run_window(Selection *skin = nullptr, const char *root = nullptr,
               const std::filesystem::path &file = settings::profile());
int run_window(play::ScoreSaves &, Selection *, const char *, const std::filesystem::path &,
               Manage *, const skins::Set *);
