#pragma once
#include "selection.hpp"
#include <array>
#include <filesystem>
#include <future>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

struct lua_State;

namespace skins {
int previewScene(const std::filesystem::path &, std::optional<int>);

// One VM-owned job and the latest replacement. Only the VM touches the queue.
// Destruction stops the worker between operations and joins the current read.
class CourseTitles {
    using Labels = std::array<std::string, 10>;
    std::future<Labels> pending;
    std::stop_source cancel;
    std::vector<ConfirmedChart> queued;
    Labels labels;
    static Labels load(std::vector<ConfirmedChart> songs, std::stop_token stop);

public:
    ~CourseTitles() {
        cancel.request_stop();
    }

    void replace(std::vector<ConfirmedChart> songs);
    const Labels &poll();
};

void pushPreview(lua_State *, CourseTitles &);
} // namespace skins
