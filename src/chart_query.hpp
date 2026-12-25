#pragma once
#include "selection.hpp"
#include <SDL3/SDL.h>
#include <array>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
#include <future>
#include <stop_token>

struct lua_State;

struct ChartEntry {
    std::string title;
    ConfirmedChart chart;
};

struct ChartQuery {
    enum Sort { Name, Artist, Bpm, Length, Level, Lamp, Score, Miss, Source };

    enum Field { Order, Record, Scratch, Holds, Tempo, Count };

    std::array<int, Count> fields{Source};
    std::string text;

    struct Result {
        std::vector<int> indices;
        int unknown{};
        std::vector<SongRecord> records;
    };

    Result run(const std::vector<ChartEntry> &, std::stop_token,
               const std::filesystem::path &database = {}, std::vector<SongRecord> reuse = {},
               bool remember = false) const;
    bool matches(const std::string &, const SongRecord &) const;
    static ChartQuery parse(std::string_view, int sort = Source);
};

// Synchronous exchange with the trusted navigation module only.
struct QueryView {
    std::vector<ChartEntry> rows;
    std::vector<int> order;
    std::string text;
    int sort{};
    bool capture{};
    // The source order is immutable for this leaf. Back destroys the view.
    Uint64 reuseUntil{};
    std::vector<SongRecord> cache;

    void invalidate() {
        cache.clear();
        reuseUntil = 0;
    }
};

void pushQueryView(lua_State *, QueryView *, const std::vector<std::string> &);

// Main thread only. One worker owns the copied list until completion. The modal
// locks navigation and cancellation discards the result before releasing the lock.
class QueryEditor {
    ChartQuery draft, applied;
    bool sorting{};
    std::string composition;
    SDL_Window *window{};
    std::future<ChartQuery::Result> pending;
    std::stop_source cancel;
    bool discarded{};
    Uint64 clearAt{};
    void close(Selection &);
    void submit(Selection &);
    void publish(Selection &, std::vector<int>);
    void status(Selection &, std::string);
    bool edit(const SDL_Event &, SDL_Scancode);

public:
    ~QueryEditor();

    bool active() const {
        return window;
    }

    bool begin(SDL_Window *, Selection &, int direction = 0);
    void input(const SDL_Event &, Selection &);
    void poll(Selection &);

    bool busy() const {
        return pending.valid();
    }

    void checkVisible(Selection &);
};
