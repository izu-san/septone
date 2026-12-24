#pragma once
#include "play.hpp"
#include "sprite.hpp"
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

namespace play {
// Cairo native premultiplied ARGB32. One immutable latest frame per track.
struct Pixels {
    int width, height;
    int64_t timeUs;
    std::vector<uint32_t> data;
};

using Image = std::shared_ptr<Pixels>;
// One straight-alpha frame from a bounded local BMP or JPEG.
std::shared_ptr<const skin::Sheet> artwork(const std::filesystem::path &);

class Video {
    std::optional<Cue> current;
    // Renderer owns active. The worker takes only the newest pending cue.
    // Each cue has a private mailbox so a cancelled job cannot publish into
    // a replacement. Destruction joins before releasing the queue.
    struct Job;
    std::shared_ptr<Job> active, pending;
    std::mutex mutex;
    std::condition_variable_any changed;
    void decode(std::stop_token);
    std::jthread worker;

public:
    ~Video();
    Image sample(std::optional<Cue>, int64_t, const Timeline &,
                 const std::filesystem::path &, bool);
};
} // namespace play
