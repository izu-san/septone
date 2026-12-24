#include "note_renderer.hpp"
#include <algorithm>
#include <format>

namespace play {
namespace {
std::string number(int v) {
    return std::to_string(v);
}

// Geometry and sampled art are valid only during this marker.
struct Lanes {
    NoteSurface &canvas;
    const Snapshot &s;
    const Timeline &t;
    const bms::Mapping &mapping;
    const std::map<std::string, Element> &items;
    const Projection &projection;
    const settings::LaneView &v = s.options.view;
    int64_t display = projection.display;
    double cover = projection.cover;
    float speed = projection.speed;
    double lift = v.effectiveLift() / 1000.;
    double start = t.distance(display);

    double offset(int64_t us) const {
        return (t.distance(us) - start) * speed;
    }

    void guides() const {
        for (int i = 0; i < 8; i++) {
            auto &lane = items.at("lane" + number(i + 1));
            auto line = 1080 - lane.y - lane.h * lift;
            if (enabled(v.assist, Assist::JudgmentGuide)) {
                for (int ms : {220, 150, 60, 20}) {
                    auto d = offset(display + (ms + (i == 7 ? 10 : 0)) * 10 * t.rules.rank);
                    double h = lane.h * (1 - lift) * std::min(d, 1 - cover);
                    canvas.box(lane.x, line - h, lane.w - 2, h,
                               ms == 20    ? 0x50ccff
                               : ms == 60  ? 0xffff33
                               : ms == 150 ? 0xff9933
                                           : 0xff3333,
                               .35);
                }
            }
        }

        if (enabled(v.assist, Assist::BpmGuide)) {
            for (auto it =
                     std::ranges::upper_bound(t.scroll, display, {}, &Timeline::Segment::timeUs);
                 it != t.scroll.end() && offset(it->timeUs) < 1 - cover; ++it) {
                auto &lane = items.at("lane1");
                canvas.label(lane.x,
                             1080 - lane.y - lane.h * (lift + (1 - lift) * offset(it->timeUs)), 18,
                             it->bpm ? std::format("{:.1f}", it->bpm) : "STOP");
            }
        }
        canvas.finishGuides();
    }

    bool tile(int i, SDL_FRect clip, std::string kind, double pos, double height = 0) const {
        auto it = items.find(kind + number(i + 1));
        if (it == items.end() || it->second.path.empty()) {
            return false;
        }

        auto e = it->second;
        e.y = pos;
        if (height > 0) {
            e.h = height;
        }
        e.clip = clip;
        return canvas.drawTile(e);
    }

    void hold(const scoring::Note &n, int i, SDL_FRect clip, double bottom, double top) const {
        auto index = size_t(&n - t.notes.data());
        bool active = s.activeHold(i, index);
        auto available = [&](std::string kind) { return items.contains(kind + number(i + 1)); };
        bool hell = n.type == bms::Hold::HCN && available("hcnbody");
        std::string body = active && available("lnactive") ? "lnactive" : "lnbody";
        if (hell) {
            bool modern = available("hcnbodyActive");
            body = modern ? (active ? "hcnbodyActive" : "hcnbody")
                          : (active ? "hcnbody" : "hcnactive");
            if (!active && s.passing[i] == index) {
                body = modern ? (s.gaining[i] ? "hcnbodyReactive" : "hcnbodyMiss")
                              : (s.gaining[i] ? "hcndamage" : "hcnreactive");
            }

            if (!available(body)) {
                body = "hcnbody";
            }
        } else if (n.type == bms::Hold::CN) {
            if (available("lnbodyActive")) {
                body = active ? "lnbodyActive" : "lnbody";
            } else {
                body = !active && available("lnactive") ? "lnactive" : "lnbody";
            }
        }

        if (top > bottom) {
            tile(i, clip, body, bottom, top - bottom);
        }
        tile(i, clip, hell ? "hcnend" : "lnend", top);
        tile(i, clip, hell ? "hcnstart" : "lnstart", bottom);
    }

    void note(const scoring::Note &n, bool mine = false) const {
        auto i = mapping[n.lane];
        auto &lane = items.at("lane" + number(i + 1));
        auto y = [&](int64_t time) {
            return lane.y + lane.h * (lift + (1 - lift) * std::clamp(offset(time), 0., 1.));
        };
        SDL_FRect clip{lane.x, float(lane.y + lane.h * lift), lane.w, float(lane.h * (1 - lift))};
        auto bottom = y(n.startUs);
        if (mine) {
            if (!tile(i, clip, "mine", bottom)) {
                // Keep damaging objects visible even on skins without mine art.
                static const skin::Sheet warning(0xffff3030u);
                Element marker{};
                marker.x = lane.x;
                marker.y = bottom;
                marker.w = lane.w;
                marker.h = 18;
                marker.sw = marker.sh = 1;
                marker.clip = clip;
                canvas.drawMarker(warning, marker);
            }

            return;
        }

        if (enabled(v.assist, Assist::ShowProcessed) && s.last &&
            s.last->note == size_t(&n - t.notes.data()) &&
            items.contains("processed" + number(i + 1))) {
            tile(i, clip, "processed", bottom);
            return;
        }

        if (n.endUs) {
            hold(n, i, clip, bottom, y(*n.endUs));
        } else {
            tile(i, clip, "note", bottom);
        }
    }
};
} // namespace

void NoteRenderer::collect(const Selection &skin) {
    items.clear();
    for (const auto &e : skin.items()) {
        if (e.kind == ElementKind::Lane || e.kind == ElementKind::LaneCell) {
            items[e.id.substr(6)] = e;
        }
    }
}

void NoteRenderer::draw(NoteSurface &surface, const Snapshot &s, const Projection &projection) {
    const auto display = projection.display;
    readings.bpm = int(std::clamp(t.segment(display).running, 0., 1000000.));
    readings.duration = t.durationAt(display, projection.speed, projection.cover);

    const Lanes lanes{surface, s, t, mapping, items, projection};
    lanes.guides();
    auto first = std::ranges::lower_bound(t.notes, display, {}, &scoring::Note::startUs);
    for (auto it = std::ranges::lower_bound(t.mines, display, {}, &bms::LaneEvent::timeUs);
         it != t.mines.end() && lanes.offset(it->timeUs) <= 1; ++it) {
        lanes.note({it->lane, it->timeUs}, true);
    }

    // Include holds whose heads have passed the line.
    if (passed > first) {
        passed = t.notes.begin();
        holds = {};
    }

    while (passed != first) {
        if (passed->endUs) {
            holds[passed->lane] = &*passed;
        }
        ++passed;
    }

    for (auto n : holds) {
        if (n && *n->endUs >= display) {
            lanes.note(*n);
        }
    }

    for (auto it = first; it != t.notes.end() && lanes.offset(it->startUs) <= 1; ++it) {
        lanes.note(*it);
    }
}
} // namespace play
