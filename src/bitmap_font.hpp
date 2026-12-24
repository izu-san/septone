#pragma once
#include "text.hpp"
#include <filesystem>
#include <map>
#include <optional>

namespace skin {
// Text-format BMFont with unpacked PNG or BGRA TGA pages. Decode pages on first
// use.
class BitmapFont {
public:
    explicit BitmapFont(const std::filesystem::path &);
    std::optional<TextMetrics> draw(const std::string &, const TextStyle &,
                                    Target, SDL_FRect);

private:
    struct Letter {
        int x, y, width, height, left, top, advance, page;
    };

    struct Page {
        std::string path;
        std::optional<Sheet> sheet;
    };

    std::map<unsigned, Letter> letters;
    std::map<int, Page> pages;
    std::map<std::pair<int, int>, int> kerning;
    int size{}, ascent{}, left{}, right{};
    bool valid{}, reportedMissing{};
    size_t remainingPixels = 8192u * 8192u; // Shared by all pages of a face.
};
} // namespace skin
