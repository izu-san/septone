#pragma once
#include <cerrno>
#include <cstdint>
#include <sched.h>

namespace audio {
constexpr int outputPolicy(int policy) {
    const int flags = policy & SCHED_RESET_ON_FORK;
    return (policy & ~SCHED_RESET_ON_FORK) == SCHED_IDLE ? SCHED_OTHER | flags : policy;
}

struct OutputPolicy {
    uint32_t node = UINT32_MAX;
    int before = -1;
    int after = -1;
    int error{};

    // Only the PipeWire control loop may change its own scheduling class.
    void configure(uint32_t id) {
        node = id;
        before = sched_getscheduler(0);
        if (before < 0) {
            error = errno;
            return;
        }

        const int target = outputPolicy(before);
        if (target != before) {
            const sched_param parameters{};
            if (sched_setscheduler(0, target, &parameters) != 0) {
                error = errno;
            }
        }

        after = sched_getscheduler(0);
        if (after < 0) {
            error = errno;
        }
    }
};
} // namespace audio
