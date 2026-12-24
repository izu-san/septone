#pragma once
#include <SDL3/SDL.h>
#include <filesystem>
#include <string>
#include <vector>

namespace launch {
struct Library {
    std::vector<std::string> roots, tables;
    std::string status, input;
    int row = 0;
    SDL_Scancode editing = SDL_SCANCODE_UNKNOWN;
    bool dirty = false, ready = false, warning = false;
    explicit Library(const std::filesystem::path &snapshot);
    Library(const Library &) = delete;
    ~Library();
    bool handle(const SDL_Event &);

    bool busy() const { return process; }

    void poll();

private:
    SDL_Process *process = nullptr;
    std::string directory, buffer, revision, result;
    Uint64 started = 0;
    void start(const std::string &);
    void stop();
};
}
