#pragma once
#include <SDL3/SDL.h>
#include <optional>
#include <string>
#include <vector>

namespace presentation {
enum Mode { Windowed, Borderless, Exclusive };

struct Size {
    int w = 960, h = 540, rate = 0;
    bool operator==(const Size &) const = default;
};

struct Preferences {
    uint64_t monitor{};
    int mode{};
    Size size;
    bool sync = true;
    int cap{};
    bool valid() const;
    bool operator==(const Preferences &) const = default;
};

struct Output {
    SDL_DisplayID id;
    uint64_t key;
    std::string name;
    Size desktop;
    SDL_Rect usable;
    std::vector<Size> modes;
};

SDL_Rect fit(int w, int h, int x = 16, int y = 9);
std::optional<SDL_FPoint> pointer(float x, float y, SDL_Rect viewport);

class Manager {
    // Borrowed on the SDL event thread. No SDL display pointers survive a call.
    SDL_Window *window{};
    SDL_DisplayID current{};
    bool held{}, recovering{};
    bool matches(const Preferences &, SDL_DisplayID) const;
    bool set(const Preferences &);
    void scan();
    void recover();
    void publish(const Preferences &, SDL_DisplayID);

public:
    std::vector<Output> outputs;
    Preferences live;
    std::string notice;
    const Output *find(uint64_t key) const;
    std::string label(const Preferences &, int item) const;
    void cycle(Preferences &, int item) const;
    void start(SDL_Window *, const Preferences &);
    bool apply(const Preferences &);
    void restorePacing(const Preferences &);
    bool event(const SDL_Event &, bool accepted, bool editing,
               const Preferences &);
};
} // namespace presentation
