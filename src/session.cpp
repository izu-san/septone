#include "device.hpp"
#include "stage.hpp"
#include <algorithm>
namespace play {
namespace fs = std::filesystem;
Attempt::Attempt(const Timeline &t, const audio::Song &song,
                 bms::Mapping mapping)
    : timeline(t), judge(t.notes, {t.rules.total, t.rules.rank}), engine(song) {
  for (int i = 0; i < 8; i++)
    source.at(mapping[i]) = i;
}
void Attempt::input(int lane, bool down, int64_t captureUs, bool focus) {
  if (lane < 0 || lane >= 8 || view.screen != Screen::Game)
    return;
  unsigned bit = 1u << lane;
  if (bool(view.held & bit) == down)
    return;
  if (auto time = engine.edge(source[lane], !down, captureUs, 0, !focus)) {
    if (*time <= watermark)
      view.loss = true;
    judge.input({source[lane], std::max(*time, watermark + 1), down});
    view.held ^= bit;
  }
}

void Attempt::tick(int64_t nowUs) {
  if (view.screen != Screen::Game || !engine.active())
    return;
  view.now = std::max(view.now, engine.songTime(nowUs));
  watermark = std::max(watermark, view.now - 20000);
  judge.advance(watermark);
  auto &result = judge.result();
  while (seen < result.trace.size()) {
    view.last = result.trace[seen++];
    if (view.last->grade == scoring::Grade::Bad ||
        view.last->grade == scoring::Grade::Miss)
      view.miss = view.last->time;
  }
  view.loss |= engine.lost || engine.overloaded;
  if (watermark >= timeline.finish) {
    view.screen = Screen::Result;
    view.lamp = result.lamp;
  }
}
bool control(Snapshot &s, bms::Mapping &mapping, std::mt19937 &rng,
             SDL_Scancode code) {
  if (s.screen == Screen::Decide) {
    if (code == SDL_SCANCODE_RIGHT)
      s.mode = (s.mode + 1) % 3;
    if (code == SDL_SCANCODE_RETURN || code == SDL_SCANCODE_KP_ENTER) {
      mapping = bms::layout(bms::Mode(s.mode), rng());
      s.screen = Screen::Game;
      return true;
    }
    return false;
  }
  if (code == SDL_SCANCODE_R || (code == SDL_SCANCODE_N && s.mode == 2)) {
    if (code == SDL_SCANCODE_N)
      mapping = reroll(mapping, rng);
    s = Snapshot{Screen::Game, s.mode};
    return true;
  }
  if (code == SDL_SCANCODE_B)
    s.hidden = !s.hidden;
  return false;
}
void persist(Snapshot &view, std::optional<history::Record> &pending,
             const fs::path &path) {
  if (!pending)
    return;
  try {
    view.records =
        history::save(path.empty() ? history::database() : path, *pending)
            .lines();
    view.unsaved = false;
    pending.reset();
  } catch (const std::exception &e) {
    std::fprintf(stderr, "Score save failed: %s\n", e.what());
    view.unsaved = true;
    view.records = {"History unavailable"};
  }
}
void run(SDL_Window *selection, const fs::path &path, const fs::path &root,
         const bms::Source &source, const std::string &chartId) {
  auto seed = std::random_device{}();
  std::seed_seq lanes{seed, 0x4c414e45u};
  std::mt19937 rng(lanes);
  auto chart = source.decode(seed, true);
  Timeline timeline(chart);
  auto song = audio::prepare(chart, path.parent_path());
  for (auto &warning : song.warnings)
    std::fprintf(stderr, "Warning: %s\n", warning.c_str());
  auto keys = audio::bindings("zsxdcfva");
  SDL_HideWindow(selection);
  std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
      SDL_CreateWindow("Septone Play", 960, 540, 0), SDL_DestroyWindow);
  if (!window)
    throw std::runtime_error(SDL_GetError());
  auto xid = SDL_GetNumberProperty(SDL_GetWindowProperties(window.get()),
                                   SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
  if (!xid)
    throw std::runtime_error("Play requires X11");
  Snapshot next;
  std::optional<history::Record> pending;
  auto mapping = bms::layout(bms::Mode::Normal, 0);
  unsigned generation = 0;
  for (;;) {
    // Each generation owns all mutable state. Renderer joins first, then
    // PipeWire stops before the engine or borrowed PCM can be released.
    Stage stage;
    Attempt attempt(timeline, song, mapping);
    auto &s = attempt.view;
    s = stage.state = next;
    auto &engine = attempt.engine;
    std::optional<audio::Device> device;
    auto start = SDL_GetTicksNS();
    if (s.screen == Screen::Game) {
      std::fprintf(stderr, "Seed %u attempt %u mapping", seed, ++generation);
      for (auto v : mapping)
        std::fprintf(stderr, " %d", v);
      std::fprintf(stderr, "\n");
    }
    auto dir = path.parent_path();
    std::jthread renderer([&, mapping](std::stop_token token) {
      stage.draw(token, xid, root, dir, timeline, mapping,
                 song.warnings.size());
    });
    int64_t frames = 0;
    auto last = SDL_GetTicks();
    bool transition = false;
    while (!transition) {
      if (stage.failed)
        throw std::runtime_error("Cannot render play stage");
      SDL_Event e;
      auto pump = SDL_GetTicksNS();
      while (!transition && SDL_PollEvent(&e)) {
        if (e.type == SDL_EVENT_QUIT) {
          SDL_PushEvent(&e);
          return;
        }
        if (e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
          return;
        if (e.common.timestamp < start)
          continue;
        if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST &&
            e.window.windowID == SDL_GetWindowID(window.get()) &&
            s.screen == Screen::Game) {
          for (int i = 0; i < 8; i++)
            attempt.input(i, false, audio::capture(e.common.timestamp), true);
        }
        if ((e.type != SDL_EVENT_KEY_DOWN && e.type != SDL_EVENT_KEY_UP) ||
            e.key.repeat || e.key.windowID != SDL_GetWindowID(window.get()))
          continue;
        auto code = e.key.scancode;
        if (e.key.down) {
          if (code == SDL_SCANCODE_ESCAPE)
            return;
          if (s.screen == Screen::Result && code == SDL_SCANCODE_S && pending)
            persist(s, pending);
          if (control(s, mapping, rng, code)) {
            pending.reset();
            transition = true;
            continue;
          }
        }
        if (s.screen == Screen::Game && code >= SDL_SCANCODE_A &&
            code <= SDL_SCANCODE_Z) {
          int lane = keys[code - SDL_SCANCODE_A];
          if (lane >= 0)
            attempt.input(lane, e.key.down, audio::capture(e.key.timestamp));
        }
      }
      if (transition)
        break;
      if (!device && s.screen == Screen::Game && stage.ready) {
        device.emplace(engine);
        device->open();
        last = SDL_GetTicks();
      }
      if (device) {
        if (device->frames != frames) {
          frames = device->frames;
          last = SDL_GetTicks();
        }
        if (device->failed || SDL_GetTicks() - last > 5000)
          throw std::runtime_error("PipeWire playback unavailable");
        if (engine.active()) {
          attempt.tick(audio::capture(pump));
          if (s.screen == Screen::Result) {
            std::fprintf(stderr,
                         "Result after %lld frames, %lld non-silent blocks\n",
                         (long long)frames, (long long)device->audible.load());
            break;
          }
        }
      }
      {
        std::lock_guard lock(stage.mutex);
        stage.state = s;
      }
      SDL_Delay(2);
    }
    if (device && s.screen == Screen::Result) {
      device.reset();
      pending = history::finish(chartId, seed, s.mode, mapping, s.loss,
                                attempt.result(), timeline.rules);
      s.bp = pending->bp;
      persist(s, pending);
    }
    next = s;
  }
}
} // namespace play
