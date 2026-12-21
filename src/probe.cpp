#include "audio.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <memory>
#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <thread>
#include <xcb/xcb.h>

namespace audio {
namespace {
using namespace std::chrono_literals;
struct Device {
  Engine &engine;
  pw_thread_loop *loop = nullptr;
  pw_stream *stream = nullptr;
  bool started = false;
  std::atomic<bool> failed{};
  std::atomic<int64_t> frames{}, audible{};
  explicit Device(Engine &e) : engine(e) { pw_init(nullptr, nullptr); }
  ~Device() {
    if (started)
      pw_thread_loop_stop(loop);
    if (stream)
      pw_stream_destroy(stream);
    if (loop)
      pw_thread_loop_destroy(loop);
    pw_deinit();
  }
  static void process(void *data) {
    auto &self = *static_cast<Device *>(data);
    auto stream = self.stream;
    auto buf = pw_stream_dequeue_buffer(stream);
    if (!buf)
      return;
    auto &d = buf->buffer->datas[0];
    constexpr unsigned stride = 2 * sizeof(float);
    unsigned n = d.maxsize / stride;
    if (buf->requested)
      n = std::min<uint64_t>(n, buf->requested);
    pw_time time{};
    if (!d.data || !n || pw_stream_get_time_n(stream, &time, sizeof time) < 0 ||
        !time.rate.denom || time.now <= 0) {
      d.chunk->size = 0;
      buf->size = 0;
    } else {
      auto presentation =
          origin(time.now / 1000, time.delay, time.rate.num, time.rate.denom,
                 time.queued + time.buffered, 0);
      std::span<float> samples(static_cast<float *>(d.data), n * 2);
      self.engine.mix(samples, presentation);
      self.frames += n;
      if (std::ranges::any_of(samples, [](float v) { return v != 0; }))
        ++self.audible;
      buf->size = n;
      d.chunk->offset = 0;
      d.chunk->stride = stride;
      d.chunk->size = n * stride;
    }
    if (pw_stream_queue_buffer(stream, buf) < 0)
      self.failed = true;
  }
  void open() {
    static const pw_stream_events events{.version = PW_VERSION_STREAM_EVENTS,
                                         .process = process};
    loop = pw_thread_loop_new("septone", nullptr);
    if (!loop)
      throw std::runtime_error("PipeWire loop unavailable");
    stream = pw_stream_new_simple(
        pw_thread_loop_get_loop(loop), "Septone",
        pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY,
                          "Playback", PW_KEY_MEDIA_ROLE, "Game",
                          PW_KEY_NODE_LATENCY, "256/48000", nullptr),
        &events, this);
    if (!stream)
      throw std::runtime_error("PipeWire stream unavailable");
    alignas(8) uint8_t storage[1024];
    spa_pod_builder builder = SPA_POD_BUILDER_INIT(storage, sizeof storage);
    spa_audio_info_raw spec{};
    spec.format = SPA_AUDIO_FORMAT_F32;
    spec.rate = 48000;
    spec.channels = 2;
    spec.position[0] = SPA_AUDIO_CHANNEL_FL;
    spec.position[1] = SPA_AUDIO_CHANNEL_FR;
    const spa_pod *params[] = {
        spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat, &spec)};
    if (pw_stream_connect(stream, PW_DIRECTION_OUTPUT, PW_ID_ANY,
                          pw_stream_flags(PW_STREAM_FLAG_AUTOCONNECT |
                                          PW_STREAM_FLAG_MAP_BUFFERS),
                          params, 1) < 0 ||
        pw_thread_loop_start(loop) < 0)
      throw std::runtime_error("cannot start PipeWire playback");
    started = true;
  }
};
struct Trace {
  unsigned generation;
  int lane;
  const char *action;
  int64_t us;
};
struct Display {
  std::atomic<unsigned> held{};
  std::atomic<bool> pause{}, failed{}, loss{};
  void draw(std::stop_token stop, xcb_window_t window, Device &device) {
    std::unique_ptr<xcb_connection_t, decltype(&xcb_disconnect)> conn(
        xcb_connect(nullptr, nullptr), xcb_disconnect);
    auto c = conn.get();
    if (!c || xcb_connection_has_error(c)) {
      failed = true;
      return;
    }
    auto gc = xcb_generate_id(c);
    xcb_create_gc(c, gc, window, 0, nullptr);
    auto rect = [&](uint32_t color, int x, int y, int w, int h) {
      xcb_rectangle_t r{int16_t(x), int16_t(y), uint16_t(w), uint16_t(h)};
      xcb_change_gc(c, gc, XCB_GC_FOREGROUND, &color);
      xcb_poly_fill_rectangle(c, window, gc, 1, &r);
    };
    while (!stop.stop_requested()) {
      if (pause.exchange(false)) {
        auto frames = device.frames.load(), blocks = device.audible.load();
        std::fprintf(stderr, "Pausing rendering for 2 seconds\n");
        for (int i = 0; i < 200 && !stop.stop_requested(); ++i)
          std::this_thread::sleep_for(10ms);
        std::fprintf(stderr,
                     "Pause delta %lld frames, %lld non-silent buffers\n",
                     (long long)(device.frames - frames),
                     (long long)(device.audible - blocks));
      }
      auto mask = held.load();
      bool warning = loss || device.engine.overloaded;
      rect(warning ? 0x902020 : 0x101520, 0, 0, 480, 120);
      for (int i = 0; i < 8; i++)
        rect(mask & (1 << i) ? 0x52d5be : 0x34415a, i * 60 + 4, 8, 52, 84);
      if (device.engine.active())
        rect(0xffca70, (device.frames / 120) % 460, 100, 20, 10);
      if (xcb_flush(c) <= 0) {
        failed = true;
        return;
      }
      std::this_thread::sleep_for(16ms);
    }
  }
};
int64_t capture(uint64_t ticks) {
  auto before = SDL_GetTicksNS();
  timespec ts{};
  clock_gettime(CLOCK_MONOTONIC, &ts);
  auto mid = before + (SDL_GetTicksNS() - before) / 2;
  return ts.tv_sec * 1000000 +
         (ts.tv_nsec + int64_t(ticks) - int64_t(mid)) / 1000;
}
void run(const Song &song, const std::array<int, 26> &keys, int offset) {
  if (!SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "x11",
                               SDL_HINT_OVERRIDE) ||
      !SDL_Init(SDL_INIT_VIDEO))
    throw std::runtime_error(SDL_GetError());
  std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
      SDL_CreateWindow("Septone audio | Space pause | R retry | Esc exit", 480,
                       120, 0),
      SDL_DestroyWindow);
  if (!window)
    throw std::runtime_error(SDL_GetError());
  auto id = SDL_GetNumberProperty(SDL_GetWindowProperties(window.get()),
                                  SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
  if (!id)
    throw std::runtime_error("X11 window unavailable");
  Engine engine(song);
  Device device(engine);
  Display display;
  Ring<Trace> traces;
  std::atomic<unsigned> overflow{};
  std::jthread logger([&](std::stop_token stop) {
    while (true) {
      if (auto gen = overflow.exchange(0))
        std::fprintf(stderr, "Attempt %u audio command queue full\n", gen);
      if (auto item = traces.front()) {
        std::printf("Attempt %u lane %d %s %lld us\n", item->generation,
                    item->lane + 1, item->action, (long long)item->us);
        std::fflush(stdout);
        traces.pop();
      } else if (stop.stop_requested())
        return;
      else
        std::this_thread::sleep_for(2ms);
    }
  });
  device.open();
  std::jthread renderer(
      [&](std::stop_token stop) { display.draw(stop, id, device); });
  auto last = SDL_GetTicks();
  int64_t frames = 0;
  auto handle = [&](int lane, bool up, uint64_t stamp, bool focus = false) {
    unsigned bit = 1u << lane;
    if (bool(display.held & bit) != up)
      return;
    bool lost = engine.lost;
    if (auto us = engine.edge(lane, up, capture(stamp), offset, !focus)) {
      if (!lost && engine.lost)
        overflow = engine.generation();
      display.held ^= bit;
      if (!traces.push({engine.generation(), lane,
                        focus ? "focus-up"
                        : up  ? "up"
                              : "down",
                        *us}) ||
          engine.lost)
        display.loss = true;
    }
  };
  bool warned = false, stalled = false;
  for (;;) {
    if (display.failed)
      throw std::runtime_error("display connection failed");
    if (device.frames != frames) {
      last = SDL_GetTicks();
      frames = device.frames;
    }
    bool timeout = SDL_GetTicks() - last > 5000;
    if (device.failed || (timeout && !frames))
      throw std::runtime_error("PipeWire playback unavailable");
    if (timeout && !stalled) {
      stalled = true;
      display.held = 0;
      display.loss = true;
      SDL_SetWindowTitle(window.get(),
                         "Septone | Waiting for PipeWire | Esc exit");
    }
    if (stalled && !timeout) {
      stalled = false;
      warned = false;
    }
    if (!stalled && !warned &&
        (display.loss || (engine.active() && engine.overloaded))) {
      warned = true;
      SDL_SetWindowTitle(window.get(),
                         "Septone | Input, trace or audio lost | R retry");
    }
    SDL_Event e;
    if (!SDL_WaitEventTimeout(&e, 5))
      continue;
    if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
      return;
    if (stalled) {
      if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_ESCAPE)
        return;
      continue;
    }
    if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
      for (int i = 0; i < 8; i++)
        handle(i, true, e.common.timestamp, true);
    }
    if ((e.type != SDL_EVENT_KEY_DOWN && e.type != SDL_EVENT_KEY_UP) ||
        e.key.repeat)
      continue;
    auto code = e.key.scancode;
    if (e.key.down) {
      if (code == SDL_SCANCODE_ESCAPE)
        return;
      if (code == SDL_SCANCODE_SPACE)
        display.pause = true;
      if (code == SDL_SCANCODE_R) {
        engine.retry();
        display.held = 0;
        display.loss = false;
        warned = false;
        SDL_SetWindowTitle(window.get(),
                           "Septone audio | Space pause | R retry | Esc exit");
      }
    }
    if (code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_Z) {
      int lane = keys[code - SDL_SCANCODE_A];
      if (lane >= 0)
        handle(lane, !e.key.down, e.key.timestamp);
    }
  }
}
} // namespace
int probe(int argc, char **argv) {
  try {
    if (argc < 3 || argc > 5)
      throw std::invalid_argument(
          "Usage: septone --audio FILE [KEYS [OFFSET_US]]");
    auto keys = bindings(argc >= 4 ? argv[3] : "zsxdcfva");
    int offset = 0;
    if (argc == 5) {
      std::string_view s = argv[4];
      auto [end, err] = std::from_chars(s.begin(), s.end(), offset);
      if (err != std::errc{} || end != s.end() || offset < -1000000 ||
          offset > 1000000)
        throw std::invalid_argument("invalid microsecond offset");
    }
    std::filesystem::path path(argv[2]);
    auto song = prepare(bms::load(path, 0, true), path.parent_path());
    for (const auto &warning : song.warnings)
      std::fprintf(stderr, "Warning: %s\n", warning.c_str());
    run(song, keys, offset);
    return 0;
  } catch (const std::exception &ex) {
    std::fprintf(stderr, "%s: %s\n", argc >= 3 ? argv[2] : "audio", ex.what());
    return 1;
  }
}
} // namespace audio
