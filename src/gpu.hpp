#pragma once
#include "sprite.hpp"
#include <array>
#include <memory>

namespace skin {
// One context per Game generation, used and destroyed on the render thread.
// Window zero creates an isolated test pbuffer.
class Gpu {
    struct State;
    std::unique_ptr<State> state;

public:
    Gpu(uint32_t window, int width, int height, bool sync = true);
    ~Gpu();
    void begin();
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
