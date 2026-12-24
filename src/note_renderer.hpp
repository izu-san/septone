#pragma once
#include "stage_projection.hpp"
#include "sprite.hpp"
#include <map>

namespace play {
// Synchronous drawing operations borrowed for one notes marker.
struct NoteSurface {
    virtual void box(double, double, double, double, unsigned, double) = 0;
    virtual void label(int, int, int, const std::string &) = 0;
    virtual void finishGuides() = 0;
    virtual bool drawTile(const Element &) = 0;
    virtual void drawMarker(const skin::Sheet &, const Element &) = 0;

protected:
    ~NoteSurface() = default;
};

// One cursor per draw invocation. The timeline outlives the renderer.
struct NoteRenderer {
    const Timeline &t;
    bms::Mapping mapping;
    LaneReadings readings{};
    std::map<std::string, Element> items;
    std::vector<scoring::Note>::const_iterator passed = t.notes.begin();
    std::array<const scoring::Note *, 8> holds{};

    void collect(const Selection &skin);
    void draw(NoteSurface &, const Snapshot &, const Projection &);
};
} // namespace play
