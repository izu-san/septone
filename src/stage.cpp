#include "stage.hpp"
#include "prism.hpp"
#include "selection.hpp"
#include "video.hpp"
#include <algorithm>
#include <cairo-xcb.h>
#include <numbers>

namespace play {
namespace {
using Surface =
    std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)>;
using Context = std::unique_ptr<cairo_t, decltype(&cairo_destroy)>;
namespace fs = std::filesystem;
struct Canvas {
  std::unique_ptr<xcb_connection_t, decltype(&xcb_disconnect)> connection{
      nullptr, xcb_disconnect};
  Surface output{nullptr, cairo_surface_destroy};
  Surface buffer;
  Context ctx{cairo_create(buffer.get()), cairo_destroy};
  cairo_t *c = ctx.get();
  Canvas(uint32_t window, SDL_Point size)
      : buffer(cairo_image_surface_create(CAIRO_FORMAT_RGB24, size.x, size.y),
               cairo_surface_destroy) {
    if (cairo_status(c))
      throw std::runtime_error("cannot create frame buffer");
    cairo_scale(c, size.x / 1920., size.y / 1080.);
    if (!window)
      return;
    connection.reset(xcb_connect(nullptr, nullptr));
    auto x = connection.get();
    if (!x || xcb_connection_has_error(x))
      throw std::runtime_error("X11 unavailable");
    std::unique_ptr<xcb_get_window_attributes_reply_t, decltype(&free)> attr(
        xcb_get_window_attributes_reply(x, xcb_get_window_attributes(x, window),
                                        nullptr),
        free);
    if (!attr)
      throw std::runtime_error("window unavailable");
    for (auto s = xcb_setup_roots_iterator(xcb_get_setup(x)); s.rem;
         xcb_screen_next(&s))
      for (auto d = xcb_screen_allowed_depths_iterator(s.data); d.rem;
           xcb_depth_next(&d))
        for (auto v = xcb_depth_visuals_iterator(d.data); v.rem;
             xcb_visualtype_next(&v))
          if (v.data->visual_id == attr->visual) {
            output.reset(cairo_xcb_surface_create(x, window, v.data, 960, 540));

            return;
          }
    throw std::runtime_error("missing X11 visual");
  }
  ~Canvas() {
    // Finish Cairo's cached device before closing this stage's XCB connection.
    if (output)
      if (auto *device = cairo_surface_get_device(output.get()))
        cairo_device_finish(device);
  }
  void present() {
    Context dst(cairo_create(output.get()), cairo_destroy);
    cairo_set_source_surface(dst.get(), buffer.get(), 0, 0);
    cairo_paint(dst.get());
    cairo_surface_flush(output.get());
    if (cairo_status(c) || cairo_status(dst.get()) ||
        xcb_flush(connection.get()) <= 0)
      throw std::runtime_error("display failed");
  }
  void box(double x, double y, double w, double h, unsigned color,
           double alpha = 1) {
    cairo_set_source_rgba(c, (color >> 16) / 255., ((color >> 8) & 255) / 255.,
                          (color & 255) / 255., alpha);
    cairo_rectangle(c, x, y, w, h);
    cairo_fill(c);
  }
  void label(int x, int y, int size, const std::string &text) {
    cairo_set_font_size(c, size);
    cairo_move_to(c, x, y);
    cairo_set_source_rgb(c, 1, 1, 1);
    cairo_show_text(c, text.c_str());
  }
  void paint(cairo_surface_t *src, const Element &e) {
    double w = e.sw > 0 ? e.sw : cairo_image_surface_get_width(src);
    double h = e.sh > 0 ? e.sh : cairo_image_surface_get_height(src);
    if (w <= 0 || h <= 0 || e.w <= 0 || e.h <= 0)
      return;
    cairo_save(c);
    if (e.clip.w > 0 && e.clip.h > 0) {
      cairo_rectangle(c, e.clip.x, 1080 - e.clip.y - e.clip.h, e.clip.w,
                      e.clip.h);
      cairo_clip(c);
    }
    cairo_translate(c, e.x, 1080 - e.y - e.h);
    if (e.angle) {
      auto pivot = e.pivot();
      cairo_translate(c, pivot.x * e.w, pivot.y * e.h);
      cairo_rotate(c, -e.angle * std::numbers::pi / 180);
      cairo_translate(c, -pivot.x * e.w, -pivot.y * e.h);
    }
    cairo_scale(c, e.w / w, e.h / h);
    cairo_rectangle(c, 0, 0, w, h);
    cairo_clip(c);
    cairo_set_source_surface(c, src, -e.sx, -e.sy);
    auto filter = e.filter ? CAIRO_FILTER_BILINEAR : CAIRO_FILTER_NEAREST;
    cairo_pattern_set_filter(cairo_get_source(c), filter);
    if (e.blend == 2)
      cairo_set_operator(c, CAIRO_OPERATOR_ADD);
    if (e.blend == 4)
      cairo_set_operator(c, CAIRO_OPERATOR_MULTIPLY);
    cairo_paint_with_alpha(c, e.style.color.a / 255.);
    cairo_restore(c);
  }
  void picture(const Image &image, const Element &e) {
    if (!image)
      return;
    Surface src(cairo_image_surface_create_for_data(
                    reinterpret_cast<unsigned char *>(image->data.data()),
                    CAIRO_FORMAT_ARGB32, image->width, image->height,
                    image->width * 4),
                cairo_surface_destroy);
    paint(src.get(), e);
  }
};
// Modulate premultiplied channels before compositing so transparent
// texels cannot darken earlier layers. Keep the decoded sheet immutable.
Surface tint(cairo_surface_t *src, SDL_Color color) {
  int w = cairo_image_surface_get_width(src),
      h = cairo_image_surface_get_height(src);
  Surface out(
      cairo_image_surface_create(cairo_image_surface_get_format(src), w, h),
      cairo_surface_destroy);
  if (cairo_surface_status(out.get()))
    throw std::runtime_error("cannot tint skin image");
  cairo_surface_flush(src);
  for (int y = 0; y < h; ++y) {
    auto row = [y](cairo_surface_t *s) {
      return reinterpret_cast<uint32_t *>(
          cairo_image_surface_get_data(s) +
          size_t(y) * cairo_image_surface_get_stride(s));
    };
    auto from = row(src), to = row(out.get());
    for (int x = 0; x < w; ++x) {
      uint32_t p = from[x];
      auto channel = [p](int shift, unsigned value) {
        return ((((p >> shift) & 255) * value + 127) / 255) << shift;
      };
      to[x] = (p & 0xff000000u) | channel(16, color.r) | channel(8, color.g) |
              channel(0, color.b);
    }
  }
  cairo_surface_mark_dirty(out.get());
  return out;
}
fs::path decideBackground(const fs::path &root) {
  fs::path path;
  for (auto &f : fs::directory_iterator(root / "Luxe_Flat/customize/decide_bg"))
    if (f.is_regular_file() && f.path().extension() == ".png" &&
        (path.empty() || f.path() < path))
      path = f.path();
  return path;
}
std::string number(int v) { return std::to_string(v); }
constexpr const char *modes[] = {"NORMAL",   "MIRROR",   "RANDOM",   "R-RANDOM",
                                 "S-RANDOM", "SPIRAL",   "H-RANDOM", "ALL-SCR",
                                 "RANDOM+",  "S-RANDOM+"};
constexpr const char *gauges[] = {"ASSIST EASY", "EASY",    "NORMAL",
                                  "HARD",        "EX HARD", "HAZARD"};
constexpr const char *grades[] = {"PGREAT", "GREAT", "GOOD",
                                  "BAD",    "MISS",  "POOR"};
constexpr const char *lamps[] = {"FAILED",     "ASSIST",  "EASY",
                                 "CLEAR",      "HARD",    "EX HARD",
                                 "FULL COMBO", "PERFECT", "MAX"};
} // namespace
void Stage::draw(std::stop_token stop, uint32_t id, const fs::path &root,
                 const fs::path &dir, const Timeline &t, bms::Mapping mapping,
                 size_t warnings, Sink sink, SDL_Point size) {
  try {
    if (!sink)
      size = {960, 540};
    if (size.x <= 0 || size.y <= 0 || size.x > 8192 || size.y > 8192)
      throw std::invalid_argument("invalid capture size");
    Canvas canvas(sink ? 0 : id, size);
    Snapshot start;
    {
      std::lock_guard lock(mutex);
      start = state;
    }
    auto initial = start.screen;
    const auto rules = t.rules.label();
    std::map<std::string, Element> items;
    Selection skin(
        root / (initial == Screen::Game     ? "WMII_FHD/play/play7ac.luaskin"
                : initial == Screen::Decide ? "Luxe_Flat/decide/decide.json"
                                            : "WMII_FHD/result/result.luaskin"),
        {}, start.scores);
    timing = skin.timing;
    std::map<std::string, Surface> sheets;
    // One cached tint bounds memory even across animated color ramps.
    Surface tinted{nullptr, cairo_surface_destroy};
    cairo_surface_t *lastSheet = nullptr;
    SDL_Color lastColor{};
    auto background = initial == Screen::Decide
                          ? decideBackground(root).string()
                          : std::string{};
    if (initial == Screen::Decide && background.empty())
      throw std::runtime_error("missing Decide background");
    Video tracks[3];
    auto passed = t.notes.begin();
    std::array<const scoring::Note *, 8> holds{};
    std::string layout;
    if (start.mode < 4)
      for (int i = 0; i < 7; i++)
        layout += number(mapping[i] + 1);
    while (!stop.stop_requested()) {
      Snapshot s;
      {
        std::lock_guard lock(mutex);
        s = state;
      }
      canvas.box(0, 0, 1920, 1080, 0);
      int ex = s.last ? s.last->ex : 0;
      int active = initial == Screen::Result ? s.graph
                   : s.last                  ? int(s.last->active)
                                             : s.options.view.gauge;
      int gauge = s.last ? int(s.last->levels[active]) : active < 3 ? 20 : 100;
      auto frame = s.skin;
      frame.ex = ex;
      frame.clear = s.lamp != scoring::Lamp::Failed;
      frame.combo = s.last ? s.last->combo : 0;
      frame.gauge = s.last ? s.last->levels[active] : gauge;
      frame.gaugeType = active;
      frame.notes = t.notes.size();
      const auto &view = s.options.view;
      skin.sample(frame, 0, view, !s.hidden);
      items.clear();
      for (auto &e : skin.items()) {
        items[e.id] = e;
        const auto &path = initial == Screen::Decide ? background : e.path;
        if (path.empty() || e.id == "bga")
          continue;
        auto [it, added] =
            sheets.try_emplace(path, nullptr, cairo_surface_destroy);
        if (added)
          it->second.reset(cairo_image_surface_create_from_png(path.c_str()));
        if (cairo_surface_status(it->second.get())) {
          if (e.id.starts_with("score:"))
            continue;
          throw std::runtime_error("missing skin image: " + e.id);
        }
        auto color = e.style.color;
        if (color.r == 255 && color.g == 255 && color.b == 255)
          canvas.paint(it->second.get(), e);
        else {
          if (lastSheet != it->second.get() || color.r != lastColor.r ||
              color.g != lastColor.g || color.b != lastColor.b) {
            lastSheet = it->second.get();
            lastColor = color;
            tinted = tint(lastSheet, color);
          }
          canvas.paint(tinted.get(), e);
        }
      }
      if (initial == Screen::Game) {
        auto cues = t.at(s.now, s.miss);
        Image images[3];
        for (int i = 0; i < 3; i++)
          images[i] = tracks[i].sample(cues[i], s.now, t, dir, i == 1);
        if (items.contains("bga")) {
          auto &screen = items.at("bga");
          canvas.box(screen.x, 1080 - screen.y - screen.h, screen.w, screen.h,
                     0);
          if (!s.hidden) {
            if (images[2])
              canvas.picture(images[2], screen);
            else
              for (int i = 0; i < 2; i++)
                canvas.picture(images[i], screen);
          }
        }
        auto &v = s.options.view;
        double lift = v.lifted ? v.lift / 1000. : 0;
        double cover = v.sudden ? v.cover / 1000. : 0;
        double visible = (1 - lift) * (1 - cover);
        double speed =
            v.fix
                ? std::clamp(240000. * (1 - cover) / t.base[v.fix] / v.duration,
                             .01, 20.)
                : v.speed / 100.;
        auto display = std::max<int64_t>(0, s.now) + v.offset * 1000;
        double start = t.distance(display);
        auto offset = [&](int64_t us) {
          return (t.distance(us) - start) * speed;
        };
        double duration =
            240000. * (1 - cover) / t.segment(display).running / speed;
        for (int i = 0; i < 8; i++) {
          auto &lane = items.at("lane" + number(i + 1));
          auto line = 1080 - lane.y - lane.h * lift;
          canvas.box(lane.x, line - lane.h * visible, lane.w - 2,
                     lane.h * visible,
                     s.held & (1 << i) ? 0x326390
                     : i % 2           ? 0x0c1020
                                       : 0x202537);
          if (v.assist & 4) {
            for (int ms : {220, 150, 60, 20}) {
              auto d = offset(display +
                              (ms + (i == 7 ? 10 : 0)) * 10 * t.rules.rank);
              double h = lane.h * (1 - lift) * std::min(d, 1 - cover);
              canvas.box(lane.x, line - h, lane.w - 2, h,
                         ms == 20    ? 0x50ccff
                         : ms == 60  ? 0xffff33
                         : ms == 150 ? 0xff9933
                                     : 0xff3333,
                         .35);
            }
          }
          canvas.box(lane.x, line, lane.w, 6, 0xef5172);
        }
        if (v.assist & 32) {
          for (auto it = std::ranges::upper_bound(t.scroll, display, {},
                                                  &Timeline::Segment::time);
               it != t.scroll.end() && offset(it->time) < 1 - cover; ++it) {
            auto &lane = items.at("lane1");
            canvas.label(lane.x,
                         1080 - lane.y -
                             lane.h * (lift + (1 - lift) * offset(it->time)),
                         18, it->bpm ? std::format("{:.1f}", it->bpm) : "STOP");
          }
        }
        auto first = std::ranges::lower_bound(t.notes, display, {},
                                              &scoring::Note::start);
        // Include holds whose heads have passed the line.
        auto note = [&](const scoring::Note &n) {
          auto i = mapping[n.lane];
          auto &lane = items.at("lane" + number(i + 1));
          auto y = [&](int64_t us) {
            return 1080 - lane.y -
                   lane.h * (lift + (1 - lift) *
                                        std::clamp(offset(us), 0., 1. - cover));
          };
          auto bottom = y(n.start);
          if ((v.assist & 16) && s.last &&
              s.last->note == size_t(&n - t.notes.data())) {
            canvas.box(lane.x, bottom - 18, lane.w - 2, 18, 0x666666);
            return;
          }
          if (n.end)
            canvas.box(lane.x, y(*n.end), lane.w - 2, bottom - y(*n.end),
                       0x36b6a8);
          canvas.box(lane.x, bottom - 18, lane.w - 2, 18,
                     i == 7  ? 0xff506a
                     : i % 2 ? 0x5faaff
                             : 0xffffff);
        };
        if (passed > first) {
          passed = t.notes.begin();
          holds = {};
        }
        while (passed != first) {
          if (passed->end)
            holds[passed->lane] = &*passed;
          ++passed;
        }
        for (auto n : holds)
          if (n && *n->end >= display)
            note(*n);
        for (auto it = first;
             it != t.notes.end() && offset(it->start) <= 1 - cover; ++it)
          note(*it);
        auto &lane = items.at("lane1");
        if (s.last && s.now - s.last->time < 450000)
          canvas.label(lane.x, 660, 42,
                       std::string(grades[int(s.last->grade)]) + "  " +
                           number(s.last->combo));
        canvas.box(0, 975, 1920, 105, 0x080d1e, .95);
        canvas.box(0, 975, gauge * 19.2, 10, gauge >= 80 ? 0xff4860 : 0x52bcff);
        canvas.label(30, 1043, 33,
                     "EX " + number(ex) + " " + gauges[active] + " " +
                         number(gauge) + "%      " + layout);
        if (s.adjusting || s.now < 0) {
          canvas.label(780, 480, 32,
                       "GREEN " + number(int(std::min(1e9, duration * .6))) +
                           "    WHITE " + number(v.sudden ? v.cover : 0));
          canvas.label(780, 535, 32,
                       "SUD+ " + std::string(v.sudden ? "ON" : "OFF") +
                           "    LIFT " + number(v.lifted ? v.lift : 0));
          if (s.ready && s.now < 0)
            canvas.label(780, 610, 44, "READY");
          else if (s.adjusting && s.now < 0) {
            canvas.box(760, 565, 740, 60, prism::panel);
            canvas.label(780, 606, 30, "Release START and SELECT to continue");
          }
        }
      } else if (initial == Screen::Result) {
        cairo_save(canvas.c);
        if (auto frame = items.find("mainFrame"); frame != items.end())
          cairo_translate(canvas.c, frame->second.x < 960 ? 210 : -210, 0);
        canvas.box(340, 320, 1240, 430, 0x080d1e, .9);
        canvas.label(425, 465, 65,
                     std::string(lamps[int(s.lamp)]) + "     BP " +
                         std::to_string(s.bp));
        if (s.levels) {
          for (size_t i = 0; i < s.levels->size(); ++i) {
            auto h = (*s.levels)[i][active] * .85;
            canvas.box(430 + i * 2, 728 - h, 2, h, 0x52bcff);
          }
        }
        canvas.label(425, 550, 45,
                     "EX " + number(ex) + " / " + number(t.notes.size() * 2) +
                         "      Gauge " + number(gauge) + "%     " + layout);
        canvas.label(425, 625, 28,
                     std::string(gauges[active]) + "   " + t.rules.label() +
                         "   /   Layout " + modes[s.mode]);
        cairo_restore(canvas.c);
        canvas.box(170, 750, 1580, 275, 0x080d1e, .95);
        canvas.label(210, 798, 32,
                     s.unsaved ? "Score save failed"
                               : "Saved   /   Before this play");
        canvas.label(
            870, 798, 24,
            "1  Back      Hold 5  Reroll      6  Graph      Hold 7  Retry");
        for (size_t i = 0; i < s.records.size(); i++)
          canvas.label(210, 850 + i * 48, 26, s.records[i]);
      }
      if (s.fade > 0)
        canvas.box(0, 0, 1920, 1080, 0, s.fade);
      if (s.loss) {
        canvas.box(0, 0, 1920, 65, 0x962235);
        canvas.label(25, 45, 32, "Late input or audio loss");
      }
      if (sink) {
        cairo_surface_flush(canvas.buffer.get());
        sink({reinterpret_cast<const uint32_t *>(
                  cairo_image_surface_get_data(canvas.buffer.get())),
              size_t(size.x) * size.y},
             skin);
      } else
        canvas.present();
      ready = true;
      std::this_thread::sleep_for(std::chrono::milliseconds(12));
    }
  } catch (const std::exception &e) {
    std::fprintf(stderr, "Stage: %s\n", e.what());
    failed = true;
  }
}
} // namespace play
