// Opt-in only. Inject events into this process, never the desktop.
#include "audio.hpp"
#include <SDL3/SDL.h>
#include <thread>
using namespace std::chrono_literals;
int main(int argc, char **argv) {
  if (!SDL_Init(SDL_INIT_EVENTS))
    return 1;
  std::jthread inject([] {
    auto send = [](SDL_Scancode code, bool down, uint64_t lead = 0) {
      SDL_Event e{};
      e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
      e.key.timestamp = SDL_GetTicksNS() + lead;
      e.key.scancode = code;
      e.key.down = down;
      SDL_PushEvent(&e);
    };
    std::this_thread::sleep_for(700ms);
    send(SDL_SCANCODE_SPACE, true);
    std::this_thread::sleep_for(300ms);
    send(SDL_SCANCODE_V, true);
    std::this_thread::sleep_for(200ms);
    send(SDL_SCANCODE_V, false);
    std::this_thread::sleep_for(300ms);
    // Fill the command ring with future events and retry before they mature.
    for (int i = 0; i < 140; i++) {
      send(SDL_SCANCODE_V, true, 1000000000);
      send(SDL_SCANCODE_V, false, 1000000000);
    }
    std::this_thread::sleep_for(50ms);
    send(SDL_SCANCODE_R, true);
    std::this_thread::sleep_for(300ms);
    send(SDL_SCANCODE_V, true);
    std::this_thread::sleep_for(200ms);
    send(SDL_SCANCODE_V, false);
    std::this_thread::sleep_for(1000ms);
    send(SDL_SCANCODE_ESCAPE, true);
  });
  int result = audio::probe(argc, argv);
  inject.join();
  SDL_Quit();
  return result;
}
