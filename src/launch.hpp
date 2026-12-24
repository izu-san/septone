#pragma once
#include "library.hpp"
#include "skins.hpp"
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_surface.h>
#include <array>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

class Selection;
class TextRenderer;

namespace launch {
inline constexpr char decide[] = "Luxe_Flat/decide/decide.json";
inline constexpr char play[] = "WMII_FHD/play/play7ac.luaskin";
inline constexpr char result[] = "WMII_FHD/result/result.luaskin";
inline constexpr char course[] = "WMII_FHD/result/courseResult.luaskin";
inline constexpr std::array stages{decide, play, result, course};

using Paths = std::array<std::string, 3>;
using Profile = std::optional<Paths>;
Profile read(const std::filesystem::path &);
void save(const std::filesystem::path &, const Profile &, const Paths &);
std::string missing(const Paths &);
enum class Action { Wait, Cancel, Submit, Once };

// Main-thread filter for the transition into a new X11 window.
struct HeldKeys {
    std::array<uint8_t, 32> held{};
    bool suppressText = false;
    void reset();
    bool ignore(const SDL_Event &);
};

struct Setup {
    Paths paths;
    std::filesystem::path skinFile;
    skins::Set active;
    std::optional<skins::Editor> skins;
    std::optional<Library> library;
    int row = 0;
    std::string protection;
    std::string error;
    std::unique_ptr<Selection> prepare(const std::filesystem::path &,
                                       const Profile &, bool commit);
    void render(SDL_Surface *, TextRenderer &) const;
    Action handle(const SDL_Event &);

private:
    SDL_Scancode armed = SDL_SCANCODE_UNKNOWN;
    bool focused = true;
};

int daily();
}
