#pragma once

#include <cstdint>
#include <filesystem>
#include <stdexcept>

namespace audio {
uint64_t availableMemory(const std::filesystem::path &proc = "/proc",
                         const std::filesystem::path &groups = "/sys/fs/cgroup");

// Contains only a player-facing diagnostic, never asset names.
struct PcmError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

class PcmBudget {
public:
    static constexpr uint64_t mib = 1ULL << 20;

    explicit PcmBudget(uint32_t limitMiB) : limit(limitMiB * mib) {
    }

    // Charge output frames before allocating. Only larger songs need a
    // fresh memory estimate, after all previous buffers have been filled.
    void charge(uint64_t frames, uint64_t (*available)() = systemMemory);

private:
    static uint64_t systemMemory() {
        return availableMemory();
    }

    uint64_t limit, used = 0;
};
} // namespace audio
