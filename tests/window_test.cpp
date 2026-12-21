#include "window.hpp"
#include <SDL3/SDL.h>
#include <gtest/gtest.h>

namespace {
class Window : public testing::Test {
protected:
  void SetUp() override {
    ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO)) << SDL_GetError();
  }
  void TearDown() override { SDL_Quit(); }

  void expect_success(SDL_EventType type) {
    SDL_Event event{};
    event.type = type;
    ASSERT_TRUE(SDL_PushEvent(&event)) << SDL_GetError();
    bool shown = false;
    auto watch = [](void *data, SDL_Event *event) {
      if (event->type == SDL_EVENT_WINDOW_SHOWN)
        *static_cast<bool *>(data) = true;
      return true;
    };
    ASSERT_TRUE(SDL_AddEventWatch(watch, &shown));
    EXPECT_EQ(run_window(), 0);
    SDL_RemoveEventWatch(watch, &shown);
    EXPECT_TRUE(shown);
    EXPECT_FALSE(SDL_HasEvent(type));
    int count = -1;
    auto windows = SDL_GetWindows(&count);
    SDL_free(static_cast<void *>(windows));
    EXPECT_EQ(count, 0);
  }
};

TEST_F(Window, Quit) { expect_success(SDL_EVENT_QUIT); }
TEST_F(Window, Close) { expect_success(SDL_EVENT_WINDOW_CLOSE_REQUESTED); }
} // namespace
