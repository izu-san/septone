#pragma once
#include "sprite.hpp"
#include <array>
#include <memory>
#include <stdexcept>

namespace skin {
// Each scene uses and destroys its own context on the drawing thread.
// Window zero creates an isolated test pbuffer.
class Gpu {
    struct State;
    std::unique_ptr<State> state;

public:
    struct UploadError : std::runtime_error {
        using std::runtime_error::runtime_error;
    };

    Gpu(uint32_t window, int width, int height, bool sync = true);
    ~Gpu();
    void begin(uint32_t background = 0);
    void viewport(int x, int y, int w, int h);
    void present();
    std::vector<uint32_t> read();
    // Only register immutable sheets that outlive all draws in this stage.
    void retain(const Sheet &);
    void quad(const Sheet &, const Element &, bool, const Sheet *,
              const std::array<std::array<float, 2>, 4> &);
    // A null source reuses the last immutable video frame in this slot.
    void picture(const uint32_t *, int, int, const Element &, int slot);
};
} // namespace skin
