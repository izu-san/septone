#pragma once
#include "element.hpp"
#include "settings.hpp"
#include <algorithm>
#include <cmath>
#include <span>
#include <utility>

// One capture for the visible selection skin. Geometry uses bottom-left coordinates.
class LevelDrag {
    int slider{}, field{}, initial{};
    float start{}, range{};
    bool vertical{};

    void finish(settings::Editor &editor) {
        if (std::exchange(slider, 0) && editor.active.level(field) != initial) {
            editor.saveActive();
        }
    }

public:
    void observe(Uint32 type, settings::Editor &editor) {
        switch (type) {
        case SDL_EVENT_MOUSE_BUTTON_UP:
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        case SDL_EVENT_WINDOW_FOCUS_LOST:
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
        case SDL_EVENT_QUIT:
            finish(editor);
            break;
        }
    }

    bool begin(const settings::Editor &editor, SDL_FPoint point, std::span<const Element> items,
               int target) {
        for (auto it = items.rbegin(); it != items.rend(); ++it) {
            const auto &item = *it;
            if (item.levelId != target || !item.tint.a || std::abs(item.levelRange) < 1) {
                continue;
            }
            const SDL_FRect box{item.x, item.y, item.w, item.h};
            if (SDL_PointInRectFloat(&point, &box)) {
                slider = item.levelId;
                field = slider == 17   ? settings::Volume
                        : slider == 18 ? settings::Keysound
                                       : settings::Music;
                range = item.levelRange;
                vertical = item.vertical;
                initial = editor.active.level(field);
                start = (vertical ? point.y : point.x) - initial * range / 100;
                return true;
            }
        }
        return false;
    }

    bool move(settings::Editor &editor, SDL_FPoint point, std::span<const Element> items) {
        if (!slider) {
            return false;
        }
        if (std::ranges::find(items, slider, &Element::levelId) == items.end()) {
            finish(editor);
            return false;
        }
        const auto position = vertical ? point.y : point.x;
        const auto fraction = std::clamp((position - start) / range, 0.f, 1.f);
        editor.active.level(field) = 10 * int(std::round(fraction * 10));
        return true;
    }
};
