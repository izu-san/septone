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

namespace {
constexpr unsigned alternateScratch = 1u << 8;
constexpr unsigned controllerMask(int lane) {
  return (1u << lane) | (lane == 7 ? alternateScratch : 0u);
}
} // namespace
void Attempt::scratch(int attack, int64_t us, bool silent) {
  bool held = (keyboardHeld & (1u << 7)) || (buttonHeld & controllerMask(7)) ||
              motion.direction;
  bool reverse = attack && lastAttack && attack != lastAttack;
  if (attack || !held)
    lastAttack = attack;
  if (!reverse || !(view.held & (1u << 7))) {
    input(7, held, us, silent);
    return;
  }
  // Advance past automatic tails before deciding whether to audition.
  auto time = engine.edge(7, false, us, 0, false);
  if (!time)
    return;
  auto stamp = std::max(*time, watermark + 1);
  judge.advance(stamp - 1);
  if (!judge.holdingScratch()) {
    view.loss |= *time <= watermark;
    engine.edge(7, false, us, 0);
    judge.input({7, stamp, true});
  }
}
void Attempt::expireMotion(int64_t us) {
  if (motion.expire(us))
    scratch(0, motion.deadline);
}
void Attempt::axis(int value, int64_t us) {
  expireMotion(us);
  if (view.screen != Screen::Game || !engine.active())
    return;
  auto c = view.options.calibration();
  if (!c.axis)
    return;
  if (auto attack = motion.sample(c, value, us))
    scratch(attack, us);
}
void Attempt::key(SDL_Scancode code, bool down, int64_t captureUs,
                  bool repeat) {
  expireMotion(captureUs);
  if (repeat)
    return;
  // Both physical Enter keys share a binding. Release after the last up.
  if (settings::normalize(code) == SDL_SCANCODE_RETURN) {
    unsigned bit = code == SDL_SCANCODE_RETURN ? 1u : 2u;
    if (down)
      enterHeld |= bit;
    else
      enterHeld &= ~bit;
    down = enterHeld != 0;
  }
  int lane = view.options.lane(code);
  if (lane < 0)
    return;
  unsigned bit = 1u << lane;
  if (down && (keyboardHeld & bit))
    return;
  if (down)
    keyboardHeld |= bit;
  else
    keyboardHeld &= ~bit;
  if (lane == 7)
    return scratch(down ? 1 : 0, captureUs);
  input(lane, down || (buttonHeld & controllerMask(lane)), captureUs);
}
void Attempt::button(int action, bool down, int64_t captureUs) {
  expireMotion(captureUs);
  int lane = action == settings::SecondScratch ? 7 : action - settings::Key1;
  if (lane < 0 || lane >= 8)
    return;
  unsigned bit = 1u << lane;
  unsigned sourceBit =
      action == settings::SecondScratch ? alternateScratch : bit;
  if (down && (buttonHeld & sourceBit))
    return;
  if (down)
    buttonHeld |= sourceBit;
  else
    buttonHeld &= ~sourceBit;
  if (lane == 7)
    return scratch(down ? (action == settings::SecondScratch ? -1 : 1) : 0,
                   captureUs);
  bool held = (keyboardHeld & bit) || (buttonHeld & controllerMask(lane));
  input(lane, held, captureUs);
}
void Attempt::disconnect(int64_t captureUs) {
  expireMotion(captureUs);
  motion = {};
  buttonHeld = 0;
  scratch(0, captureUs, true);
  for (int i = 0; i < 7; i++)
    if (!(keyboardHeld & (1u << i)))
      input(i, false, captureUs, true);
}
void Attempt::blur(int64_t captureUs) {
  expireMotion(captureUs);
  motion = {};
  lastAttack = 0;
  buttonHeld = keyboardHeld = enterHeld = 0;
  for (int i = 0; i < 8; i++)
    input(i, false, captureUs, true);
}
void Attempt::tick(int64_t nowUs) {
  if (view.screen != Screen::Game || !engine.active())
    return;
  expireMotion(nowUs);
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
    // The editor still tracks physical holds until release across screens.
    view.held = 0;
    view.lamp = result.lamp;
  }
}
bool control(Snapshot &s, bms::Mapping &mapping, std::mt19937 &rng,
             SDL_Scancode code) {
  using namespace settings;
  const auto &keys = s.options.keys;
  code = normalize(code);
  if (s.screen == Screen::Decide) {
    if (code == keys[Layout])
      s.mode = (s.mode + 1) % 3;
    if (code == keys[Open]) {
      mapping = bms::layout(bms::Mode(s.mode), rng());
      s.screen = Screen::Game;
      return true;
    }
    return false;
  }
  if (code == keys[Retry] || (code == keys[Reroll] && s.mode == 2)) {
    if (code == keys[Reroll])
      mapping = reroll(mapping, rng);
    s = Snapshot{Screen::Game, s.mode, s.options};
    s.hidden = !s.options.visible;
    return true;
  }
  if (s.screen == Screen::Game && code == keys[Bga])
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
Command dispatch(Attempt &attempt, bms::Mapping &mapping, std::mt19937 &rng,
                 const SDL_Event &e, SDL_WindowID window, int64_t captureUs) {
  auto &s = attempt.view;
  if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST && e.window.windowID == window &&
      s.screen == Screen::Game)
    attempt.blur(captureUs);
  if ((e.type != SDL_EVENT_KEY_DOWN && e.type != SDL_EVENT_KEY_UP) ||
      e.key.windowID != window)
    return Command::None;
  if (e.key.down && !e.key.repeat) {
    auto code = settings::normalize(e.key.scancode);
    const auto &keys = s.options.keys;
    if (code == keys[settings::Leave])
      return Command::Leave;
    if (s.screen == Screen::Result && code == keys[settings::Save])
      return Command::Save;
    if (control(s, mapping, rng, code))
      return Command::Start;
  }
  if (s.screen == Screen::Game)
    attempt.key(e.key.scancode, e.key.down, captureUs, e.key.repeat);
  return Command::None;
}
Command joystick(Attempt &attempt, bms::Mapping &mapping, std::mt19937 &rng,
                 settings::Editor &editor, const SDL_Event &event, bool focused,
                 int64_t time) {
  using namespace settings;
  attempt.expireMotion(time);
  if (event.type == SDL_EVENT_JOYSTICK_AXIS_MOTION &&
      editor.acceptsAxis(event.jaxis, focused))
    attempt.axis(event.jaxis.value, time);
  auto previous = editor.current();
  int edge = editor.joystick(event, focused);
  if (previous && previous != editor.current())
    attempt.disconnect(time);
  if (!edge)
    return Command::None;
  auto &s = attempt.view;
  auto context = s.screen == Screen::Game     ? GameContext
                 : s.screen == Screen::Decide ? DecideContext
                                              : ResultContext;
  int action = s.options.pad.action(std::abs(edge), context);
  if (action < 0)
    return Command::None;
  if ((action >= Key1 && action <= Scratch) || action == SecondScratch) {
    attempt.button(action, edge > 0, time);
    return Command::None;
  }
  if (edge < 0)
    return Command::None;
  if (action == Leave)
    return Command::Leave;
  if (action == Save)
    return Command::Save;
  return control(s, mapping, rng, s.options.keys[action]) ? Command::Start
                                                          : Command::None;
}
void applyVolume(audio::Song &song, int volume) {
  if (volume != 100)
    for (auto &[_, pcm] : song.pcm)
      for (float &v : pcm)
        v *= volume / 100.f;
}
void run(SDL_Window *selection, const fs::path &path, const fs::path &root,
         const bms::Source &source, const std::string &chartId,
         const settings::Options &options, settings::Editor *editor) {
  auto seed = std::random_device{}();
  std::seed_seq lanes{seed, 0x4c414e45u};
  std::mt19937 rng(lanes);
  auto chart = source.decode(seed, true);
  Timeline timeline(chart);
  SDL_HideWindow(selection);
  auto song = audio::prepare(chart, path.parent_path());
  for (auto &warning : song.warnings)
    std::fprintf(stderr, "Warning: %s\n", warning.c_str());
  applyVolume(song, options.volume);
  std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
      SDL_CreateWindow("Septone Play", 960, 540, 0), SDL_DestroyWindow);
  if (!window)
    throw std::runtime_error(SDL_GetError());
  auto xid = SDL_GetNumberProperty(SDL_GetWindowProperties(window.get()),
                                   SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
  if (!xid)
    throw std::runtime_error("Play requires X11");
  Snapshot next{Screen::Decide, 0, options};
  next.hidden = !options.visible;
  std::optional<history::Record> pending;
  auto mapping = bms::layout(bms::Mode::Normal, 0);
  settings::InputFocus focus{SDL_GetWindowID(window.get()),
                             SDL_GetKeyboardFocus() == window.get()};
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
        focus.observe(e);
        Command command;
        if (editor && e.type >= SDL_EVENT_JOYSTICK_AXIS_MOTION &&
            e.type <= SDL_EVENT_JOYSTICK_REMOVED) {
          command = joystick(
              attempt, mapping, rng, *editor, e, focus.accepts(e, start),
              audio::capture(std::max(start, e.common.timestamp)));
        } else {
          if (e.common.timestamp < start)
            continue;
          command = dispatch(attempt, mapping, rng, e, focus.window,
                             audio::capture(e.common.timestamp));
        }
        switch (command) {
        case Command::Leave:
          return;
        case Command::Save:
          persist(s, pending);
          break;
        case Command::Start:
          pending.reset();
          transition = true;
          break;
        case Command::None:
          break;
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
