#pragma once

// Call on the main thread with SDL video initialized.
class Selection;
int run_window(Selection *skin = nullptr, const char *root = nullptr);
