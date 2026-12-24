#pragma once
#include "stage.hpp"

namespace play {
// Each stage owns a frozen attempt. Rasterize once on its render thread.
class ResultGraphs {
    std::map<int, skin::Sheet> sheets;
    std::string timingColor, gaugeColors;
    int gaugeType = -1;
    skin::Sheet background{0}, line{0};

public:
    void gauge(const skin::Target &, Element, const Snapshot &);
    void draw(const skin::Target &, Element, const Timeline &,
              const Snapshot &);
};
} // namespace play
