#include "presentation.hpp"
#include "settings.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <memory>

namespace presentation {
namespace {
constexpr std::array limits{0, 30, 60, 90, 120, 144, 165, 240, 360, 480};

Size sizeOf(const SDL_DisplayMode &m) {
    return {m.w, m.h, int(std::round(m.refresh_rate * 1000))};
}

bool supported(Size s) {
    return s.w >= 640 && s.h >= 360 && s.w <= 8192 && s.h <= 8192 && s.rate >= 0 &&
           s.rate <= 1000000;
}

template <class Range, class T> void next(const Range &choices, T &value) {
    if (choices.empty()) {
        return;
    }

    auto i = std::ranges::find(choices, value);
    value = i == choices.end() || ++i == choices.end() ? choices.front() : *i;
}
} // namespace

bool Preferences::valid() const {
    return mode >= Windowed && mode <= Exclusive && supported(size) &&
           (mode == Exclusive || !size.rate) && std::ranges::contains(limits, cap);
}

SDL_Rect fit(int w, int h, int x, int y) {
    if (w <= 0 || h <= 0 || x <= 0 || y <= 0) {
        return {};
    }

    int a = std::min<int64_t>(w, int64_t(h) * x / y), b = std::min<int64_t>(h, int64_t(w) * y / x);
    return {(w - a) / 2, (h - b) / 2, a, b};
}

std::optional<SDL_FPoint> pointer(float x, float y, SDL_Rect r) {
    x -= r.x;
    y -= r.y;
    if (x < 0 || y < 0 || x >= r.w || y >= r.h) {
        return {};
    }

    return SDL_FPoint{x / r.w, 1 - y / r.h};
}

const Output *Manager::find(uint64_t key) const {
    for (auto &o : outputs) {
        if (!key || o.key == key) {
            return &o;
        }
    }

    return nullptr;
}

void Manager::scan() {
    outputs.clear();
    int n = 0;
    std::unique_ptr<SDL_DisplayID, decltype(&SDL_free)> ids(SDL_GetDisplays(&n), SDL_free);
    for (int i = 0; ids && i < n; ++i) {
        auto id = ids.get()[i];
        auto d = SDL_GetDesktopDisplayMode(id);
        if (!d) {
            continue;
        }

        auto name = SDL_GetDisplayName(id);
        Output o{id, 0, name ? name : "Unknown", sizeOf(*d), {}, {}};
        if (!SDL_GetDisplayUsableBounds(id, &o.usable) && !SDL_GetDisplayBounds(id, &o.usable)) {
            continue;
        }
        // Stable across enumeration changes for distinct display names.
        o.key = 14695981039346656037ULL;
        for (unsigned char c : o.name) {
            o.key = (o.key ^ c) * 1099511628211ULL;
        }

        while (!o.key || find(o.key)) {
            ++o.key;
        }
        int count = 0;
        std::unique_ptr<SDL_DisplayMode *, decltype(&SDL_free)> list(
            SDL_GetFullscreenDisplayModes(id, &count), SDL_free);
        for (int j = 0; list && j < count; ++j) {
            auto s = sizeOf(*list.get()[j]);
            if (supported(s) && !std::ranges::contains(o.modes, s)) {
                o.modes.push_back(s);
            }
        }
        outputs.push_back(std::move(o));
    }
}

std::string Manager::label(const Preferences &p, int item) const {
    using namespace settings;
    auto o = find(p.monitor);
    auto s = p.mode == Borderless && o ? o->desktop : p.size;
    switch (item) {
    case Monitor:
        return !p.monitor ? "Primary"
               : o        ? std::format("{}  {}", 1 + (o - outputs.data()), o->name)
                          : "Disconnected";
    case WindowMode:
        return p.mode == Windowed ? "Windowed" : p.mode == Borderless ? "Borderless" : "Exclusive";
    case Resolution:
        return std::format("{} × {}", s.w, s.h);
    case Refresh:
        return p.mode == Windowed || !s.rate ? "Desktop" : std::format("{:g} Hz", s.rate / 1000.);
    case Sync:
        return p.sync ? "On" : "Off";
    default:
        return p.cap ? std::to_string(p.cap) : "Unlimited";
    }
}

void Manager::cycle(Preferences &p, int item) const {
    using namespace settings;
    if (item == Sync) {
        p.sync = !p.sync;
        return;
    }

    if (item == FrameLimit) {
        next(limits, p.cap);
        return;
    }

    if (item == Monitor) {
        std::vector<uint64_t> keys{0};
        for (auto &o : outputs) {
            keys.push_back(o.key);
        }
        next(keys, p.monitor);
    }

    auto o = find(p.monitor);
    if (!o) {
        return;
    }

    if (item == WindowMode) {
        p.mode = (p.mode + 1) % (o->modes.empty() ? 2 : 3);
    }

    if (item == WindowMode || item == Monitor) {
        if (p.mode == Exclusive && o->modes.empty()) {
            p.mode = Windowed;
        }
        p.size = p.mode == Exclusive ? o->modes.front() : Size{};
    }

    if (p.mode == Borderless) {
        return;
    }

    if (item == Resolution) {
        std::vector<Size> sizes;
        auto add = [&](Size s) {
            if (p.mode == Windowed && (s.w > o->usable.w || s.h > o->usable.h)) {
                return;
            }

            if (!std::ranges::any_of(sizes, [&](Size v) { return v.w == s.w && v.h == s.h; })) {
                sizes.push_back({s.w, s.h});
            }
        };
        if (p.mode == Windowed) {
            for (Size s : {Size{640, 360}, Size{960, 540}, Size{1280, 720}, Size{1600, 900},
                           Size{1920, 1080}, Size{2560, 1440}}) {
                add(s);
            }
        }

        for (auto s : o->modes) {
            add(s);
        }
        p.size.rate = 0;
        next(sizes, p.size);
        if (p.mode == Exclusive) {
            for (auto s : o->modes) {
                if (s.w == p.size.w && s.h == p.size.h) {
                    p.size = s;
                    break;
                }
            }
        }
    }

    if (item == Refresh && p.mode == Exclusive) {
        std::vector<Size> rates;
        for (auto s : o->modes) {
            if (s.w == p.size.w && s.h == p.size.h) {
                rates.push_back(s);
            }
        }
        next(rates, p.size);
    }
}

bool Manager::matches(const Preferences &p, SDL_DisplayID id) const {
    int w, h;
    if (SDL_GetDisplayForWindow(window) != id || !SDL_GetWindowSize(window, &w, &h) ||
        bool(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != (p.mode != Windowed)) {
        return false;
    }

    if (p.mode == Windowed) {
        return w == p.size.w && h == p.size.h;
    }

    auto actual = SDL_GetCurrentDisplayMode(id);
    return actual && w == actual->w && h == actual->h &&
           (p.mode == Borderless ? !SDL_GetWindowFullscreenMode(window)
                                 : sizeOf(*actual) == p.size);
}

bool Manager::set(const Preferences &p) {
    auto o = find(p.monitor);
    if (!o || !p.valid()) {
        return false;
    }

    auto r = o->usable;
    auto w = p.mode == Windowed ? p.size.w : std::min(960, r.w);
    auto h = p.mode == Windowed ? p.size.h : std::min(540, r.h);
    if (w > r.w || h > r.h) {
        return false;
    }

    if (!SDL_SetWindowFullscreen(window, false) || !SDL_SyncWindow(window) ||
        !SDL_SetWindowSize(window, w, h) ||
        !SDL_SetWindowPosition(window, r.x + (r.w - w) / 2, r.y + (r.h - h) / 2) ||
        !SDL_SyncWindow(window)) {
        return false;
    }

    if (p.mode == Exclusive) {
        int n = 0;
        std::unique_ptr<SDL_DisplayMode *, decltype(&SDL_free)> list(
            SDL_GetFullscreenDisplayModes(o->id, &n), SDL_free);
        bool found = false;
        for (int i = 0; list && i < n; ++i) {
            if (sizeOf(*list.get()[i]) == p.size) {
                found = SDL_SetWindowFullscreenMode(window, list.get()[i]);
                break;
            }
        }

        if (!found) {
            return false;
        }
    } else if (!SDL_SetWindowFullscreenMode(window, nullptr)) {
        return false;
    }

    if (p.mode != Windowed && (!SDL_SetWindowFullscreen(window, true) || !SDL_SyncWindow(window))) {
        return false;
    }

    if (!matches(p, o->id)) {
        return false;
    }

    publish(p, o->id);
    return true;
}

void Manager::publish(const Preferences &p, SDL_DisplayID id) {
    current = id;
    live = p;
    restorePacing(p);
}

void Manager::restorePacing(const Preferences &p) {
    live.sync = p.sync;
    live.cap = p.cap;
    if (auto renderer = SDL_GetRenderer(window)) {
        SDL_SetRenderVSync(renderer, p.sync ? 1 : 0);
    }
}

void Manager::recover() {
    recovering = true;
    current = 0;
    // A timed-out fullscreen exit must not prevent the remaining requests.
    SDL_SetWindowFullscreen(window, false);
    SDL_SyncWindow(window);
    SDL_SetWindowFullscreenMode(window, nullptr);
    SDL_RestoreWindow(window);
    SDL_ShowWindow(window);
    scan();
    if (auto o = find(0)) {
        auto r = o->usable;
        Preferences safe;
        safe.sync = live.sync;
        safe.cap = live.cap;
        safe.size = {std::min(960, r.w), std::min(540, r.h)};
        SDL_SetWindowSize(window, safe.size.w, safe.size.h);
        SDL_SetWindowPosition(window, r.x + (r.w - safe.size.w) / 2, r.y + (r.h - safe.size.h) / 2);
        SDL_SyncWindow(window);
        publish(safe, o->id);
        recovering = !matches(safe, o->id);
    }
    notice = !recovering ? "Display unavailable. Using a safe window."
                         : "Display recovery failed. Check your monitor.";
}

bool Manager::apply(const Preferences &p) {
    if (!window) {
        return false;
    }

    scan();
    recovering = false;
    if (set(p)) {
        notice.clear();
        return true;
    }

    recover();
    return false;
}

void Manager::start(SDL_Window *w, const Preferences &p) {
    window = w;
    live.sync = p.sync;
    live.cap = p.cap;
    if (SDL_GetHintBoolean("SEPTONE_SAFE_WINDOW", false)) {
        recover();
    } else {
        apply(p);
    }
}

bool Manager::event(const SDL_Event &e, bool accepted, bool editing, const Preferences &saved) {
    if (!window) {
        return false;
    }

    if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        held = false;
    }

    if ((e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) &&
        e.key.windowID == SDL_GetWindowID(window) &&
        settings::normalize(e.key.scancode) == SDL_SCANCODE_RETURN) {
        if (e.type == SDL_EVENT_KEY_UP && held) {
            held = false;
            return true;
        }

        if (e.type == SDL_EVENT_KEY_DOWN && (held || (e.key.mod & SDL_KMOD_ALT))) {
            if (!held && !e.key.repeat && accepted && !editing) {
                held = true;
                Preferences p = live;
                p.mode = live.mode == Windowed ? Borderless : Windowed;
                p.size = saved.mode == Windowed ? saved.size : Size{};
                auto id = SDL_GetDisplayForWindow(window);
                for (auto &o : outputs) {
                    if (o.id == id) {
                        p.monitor = o.key;
                        if (p.mode == Windowed) {
                            p.size.w = std::min(p.size.w, o.usable.w);
                            p.size.h = std::min(p.size.h, o.usable.h);
                        }
                    }
                }
                apply(p);
            }

            return true;
        }
    }

    if (e.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED && live.mode == Windowed) {
        current = SDL_GetDisplayForWindow(window);
    }

    if (e.type == SDL_EVENT_DISPLAY_ADDED || e.type == SDL_EVENT_DISPLAY_REMOVED ||
        e.type == SDL_EVENT_DISPLAY_MOVED) {
        scan();
        if ((e.type == SDL_EVENT_DISPLAY_REMOVED && e.display.displayID == current) ||
            !std::ranges::contains(outputs, current, &Output::id) || !current) {
            recover();
        }

        return true;
    }

    if (e.type == SDL_EVENT_WINDOW_RESIZED || e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN ||
        e.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN || e.type == SDL_EVENT_WINDOW_MOVED) {
        // A slow WM can complete after SyncWindow times out. Re-arm the
        // mismatch check once the safe target has actually been observed.
        if (recovering) {
            if (current && matches(live, current)) {
                recovering = false;
                notice = "Display unavailable. Using a safe window.";
                return true;
            }
        } else if (e.type != SDL_EVENT_WINDOW_MOVED && !matches(live, current)) {
            recover();
            return true;
        }
    }

    return false;
}
} // namespace presentation
