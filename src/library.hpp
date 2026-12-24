#pragma once
#include <SDL3/SDL.h>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace launch {
struct LibraryTimer {
    Uint64 lastProgress = 0;

    bool expired(Uint64 now, bool progress) {
        if (progress) {
            lastProgress = now;
        }

        return now - lastProgress > 600000;
    }
};

struct Library {
    std::vector<std::string> roots;
    std::vector<std::pair<std::string, std::string>> tables;
    std::string status, input;
    int row = 0;
    SDL_Scancode editing = SDL_SCANCODE_UNKNOWN;
    bool dirty = false, ready = false, warning = false;
    explicit Library(const std::filesystem::path &snapshot);
    Library(const Library &) = delete;
    ~Library();
    bool handle(const SDL_Event &);

    bool busy() const {
        return process;
    }

    void poll();

private:
    SDL_Process *process = nullptr;
    std::string directory, buffer, revision, result;
    LibraryTimer timer;
    void start(const std::string &);
    void stop();
};
}
