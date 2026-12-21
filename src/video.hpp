#pragma once
#include "play.hpp"
#include <atomic>
#include <memory>
#include <thread>
namespace play {
// Cairo native premultiplied ARGB32. One immutable latest frame per track.
struct Pixels {
  int width, height;
  int64_t timeUs;
  std::vector<uint32_t> data;
};
using Image = std::shared_ptr<Pixels>;
class Video {
  std::optional<Cue> current;
  std::atomic<int64_t> target{};
  std::atomic<Image> latest;
  std::jthread worker;

public:
  Image sample(std::optional<Cue>, int64_t, const Timeline &,
               const std::filesystem::path &, bool);
};
} // namespace play
