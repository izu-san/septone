#pragma once
#include "settings.hpp"

// Call on the main thread with SDL video initialized.
class Selection;
int run_window(Selection *skin = nullptr, const char *root = nullptr,
               const std::filesystem::path &file = settings::profile(),
               bool *manage = nullptr);
