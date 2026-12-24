#pragma once
#include <utility>

namespace bms {
// Numeric IDs are shared by settings, replay, history and skins.
enum class Mode {
    Normal = 0,
    Mirror = 1,
    Random = 2,
    Rotate = 3,
    SRandom = 4,
    Spiral = 5,
    HRandom = 6,
    AllScratch = 7,
    RandomEx = 8,
    SRandomEx = 9
};

constexpr int modeCount = std::to_underlying(Mode::SRandomEx) + 1;

constexpr bool valid(Mode mode) {
    return mode >= Mode::Normal && mode <= Mode::SRandomEx;
}

constexpr bool hasLaneMapping(Mode mode) {
    return mode <= Mode::Rotate;
}
} // namespace bms

namespace play {
enum class Assist {
    None = 0,
    WidenJudgment = 1,
    Constant = 2,
    JudgmentGuide = 4,
    Legacy = 8,
    ShowProcessed = 16,
    BpmGuide = 32,
    RemoveMines = 64
};

struct AssistAction {
    int id;
    Assist flag;
};

inline constexpr AssistAction assistActions[]{{301, Assist::WidenJudgment}, {302, Assist::Constant},
                                              {303, Assist::JudgmentGuide}, {304, Assist::Legacy},
                                              {305, Assist::ShowProcessed}, {306, Assist::BpmGuide},
                                              {307, Assist::RemoveMines}};

constexpr Assist operator^(Assist a, Assist b) {
    return Assist(std::to_underlying(a) ^ std::to_underlying(b));
}

constexpr Assist operator|(Assist a, Assist b) {
    return Assist(std::to_underlying(a) | std::to_underlying(b));
}

constexpr bool enabled(Assist flags, Assist flag) {
    return (std::to_underlying(flags) & std::to_underlying(flag)) != 0;
}

constexpr bool valid(Assist flags) {
    constexpr auto all = Assist::WidenJudgment | Assist::Constant | Assist::JudgmentGuide |
                         Assist::Legacy | Assist::ShowProcessed | Assist::BpmGuide |
                         Assist::RemoveMines;
    return (std::to_underlying(flags) & ~std::to_underlying(all)) == 0;
}
} // namespace play
