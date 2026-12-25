#pragma once
#include <atomic>
#include <cstdint>
#include <memory>

struct _XDisplay;

namespace skin {
// Install on the main thread before SDL starts. Only private graphics displays
// consume errors. Other X clients retain their existing handler.
void initializeX11();

// Register only the private render connection, through its final XCloseDisplay.
class RenderConnection {
    _XDisplay *display{};
    std::atomic<bool> failed{};

public:
    RenderConnection() = default;
    RenderConnection(const RenderConnection &) = delete;
    RenderConnection &operator=(const RenderConnection &) = delete;
    ~RenderConnection();
    _XDisplay *open();
    void check() const;
};

class GlxWindow {
    struct State;
    std::unique_ptr<State> state;

public:
    GlxWindow(uint32_t window, bool sync);
    ~GlxWindow();
    void present();
};
}
