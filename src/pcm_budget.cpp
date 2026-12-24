#include "pcm_budget.hpp"
#include <algorithm>
#include <charconv>
#include <fstream>
#include <sstream>

namespace audio {
namespace fs = std::filesystem;

namespace {
bool number(const std::string &text, uint64_t &value) {
    auto end = text.data() + text.size();
    auto result = std::from_chars(text.data(), end, value);
    return result.ec == std::errc{} && result.ptr == end;
}

uint64_t systemAvailable(const fs::path &proc) {
    std::ifstream info(proc / "meminfo");
    for (std::string line; std::getline(info, line);) {
        if (!line.starts_with("MemAvailable:")) {
            continue;
        }

        std::istringstream fields(line);
        std::string label, amount, unit;
        uint64_t kb;
        if (fields >> label >> amount >> unit && unit == "kB" && number(amount, kb) &&
            kb <= UINT64_MAX / 1024) {
            return kb * 1024;
        }

        break;
    }

    return 0;
}
} // namespace

uint64_t availableMemory(const fs::path &proc, const fs::path &groups) {
    auto available = systemAvailable(proc);
    std::ifstream membership(proc / "self/cgroup");
    for (std::string line; std::getline(membership, line);) {
        if (!line.starts_with("0::/")) {
            continue;
        }

        auto relative = fs::path(line.substr(3)).relative_path();
        if (std::ranges::find(relative, "..") != relative.end()) {
            return 0;
        }

        for (;; relative = relative.parent_path()) {
            auto dir = groups / relative;
            std::string limit, current;
            if (std::ifstream(dir / "memory.max") >> limit && limit != "max") {
                uint64_t ceiling, used;
                if (!number(limit, ceiling) ||
                    !(std::ifstream(dir / "memory.current") >> current) || !number(current, used) ||
                    used >= ceiling) {
                    return 0;
                }

                available = std::min(available, ceiling - used);
            }

            if (relative.empty()) {
                break;
            }
        }
        break;
    }

    return available;
}

void PcmBudget::charge(uint64_t frames, uint64_t (*available)()) {
    constexpr uint64_t stereo = 2 * sizeof(float), single = 1024 * mib;
    if (frames > single / stereo || frames > (limit - used) / stereo) {
        throw PcmError("Chart audio exceeds the decoded memory limit.");
    }

    auto bytes = frames * stereo;
    if (used + bytes > single && available() < bytes + single + 64 * mib) {
        throw PcmError("Insufficient memory for large bmson audio. Free memory and retry.");
    }

    used += bytes;
}
} // namespace audio
