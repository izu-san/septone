#pragma once
#include <SDL3/SDL_pixels.h>
#include <SDL3/SDL_rect.h>
#include <optional>
#include <string>

struct TextStyle {
    std::string font;
    int size = 0, align = 0, overflow = 0;
    SDL_Color color{255, 255, 255, 255};
    SDL_FRect box{}; // Bottom-left skin coordinates.
    bool filter{};
};

enum class ElementKind {
    Drawable,
    Slider,
    Density,
    Tempo,
    EmptyDensity,
    Lane,
    LaneCell,
    Notes,
    Timing,
    Distribution,
    GaugeGraph
};

struct Element {
    std::string id;
    float x, y, w, h;
    std::string text, path;
    float sx, sy, sw, sh;
    bool selected;
    TextStyle style;
    int angle{}, center{}, blend{};
    bool filter{};
    SDL_FRect clip{};
    SDL_Color tint{255, 255, 255, 255}; // Independent of the optional row label.
    // Skin traces round the interpolated color. Vertex packing truncates it.
    std::optional<SDL_Color> vertex;
    ElementKind kind{};
    std::string graphColors;
    int distributionType{};
    float delayMs{};
    bool reverse{};
    bool fit{};
    float sliderRange{}, sliderPosition{};
    int action{};
    int levelId{};
    float levelRange{};
    bool vertical{};

    SDL_FPoint pivot() const {
        int key = center >= 1 && center <= 9 ? center - 1 : 4;
        return {(key % 3) * .5f, 1.f - (key / 3) * .5f};
    }
};
