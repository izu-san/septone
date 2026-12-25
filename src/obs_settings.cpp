#include "settings.hpp"
#include "obs.hpp"
#include <algorithm>

namespace settings {
bool Editor::editOverlay(SDL_Scancode code) {
    if (selected() == Overlay && code == SDL_SCANCODE_RETURN) {
        draft->overlay = !draft->overlay;
    } else if (selected() == Port &&
               (code == SDL_SCANCODE_RETURN || code == SDL_SCANCODE_BACKSPACE)) {
        int step = SDL_GetModState() & SDL_KMOD_SHIFT ? 100 : 1;
        draft->port =
            std::clamp(draft->port + (code == SDL_SCANCODE_RETURN ? step : -step), 1024, 65535);
    } else {
        return false;
    }
    apply();
    return true;
}

std::array<std::string, 6> Editor::overlayInfo() const {
    const auto base =
        "http://127.0.0.1:" + std::to_string(serverEnabled ? serverPort : draft->port) + "/";
    return {!serverEnabled                ? "Disabled"
            : server && server->running() ? "Running"
                                          : "Error opening local port",
            base,
            base + "history.html",
            "1920 × 1080    Restart to apply changes.",
            selected() == Overlay ? "Enter toggles the overlay."
                                  : "Enter +1    Backspace -1    Shift ×100",
            "Refresh OBS after starting Septone."};
}
} // namespace settings
