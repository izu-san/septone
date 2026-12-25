#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <string_view>
#include <filesystem>
#include <memory>
#include <optional>
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <thread>
#include <vector>

struct SongDetails;

namespace play {
struct Generation;
}

namespace obs {
using Clock = std::chrono::steady_clock;

struct Route {
    int code;
    std::string path;
};

Route route(std::string_view, int);
nlohmann::json historyJson(const std::filesystem::path &, std::string);
std::string_view option(int);
int clearId(int);
std::optional<int> bestScore(const std::filesystem::path &, const std::string &);

struct Key {
    int64_t count{}, since = -1, sum{}, releases{};
};

struct Frame {
    uint64_t serial{}, generation{}, sequence{};
    std::array<Key, 9> keys{};
    std::array<int, 6> counts{};
    int64_t time{}, bp{};
    int state{}, combo{}, maximum{}, type{}, lamp{};
    float gauge{};
    bool result{}, course{};
};

// Single producer, single consumer. The producer owns back, consumer owns front.
// Exchange transfers exclusive ownership of the middle slot including its dirty flag.
class Channel {
    std::array<Frame, 1024> queue;
    std::atomic<unsigned> head{}, tail{};
    std::array<Frame, 3> overflow;
    unsigned back = 0, front = 1;
    static constexpr unsigned dirty = 4;
    std::atomic<unsigned> middle{2};

public:
    void push(const Frame &);
    bool pop(Frame &);
};
struct Metadata;

struct Feed {
    Channel channel;
    std::atomic<std::shared_ptr<const Metadata>> metadata;
    std::filesystem::path database;
    std::atomic<bool> failed{};
};

struct Status {
    std::shared_ptr<const Metadata> meta;
    Frame frame;
    std::string json, keys;
    std::vector<std::array<int, 6>> seconds;
    std::vector<double> differences;
    std::string bestHash;
    int best{};
    int64_t last = -500;
    bool accept(Feed &, const Frame &);
    void update();
};

void serve(std::stop_token, int, Feed &);

class Server {
    std::unique_ptr<Feed> feed;
    Frame frame;
    Clock::time_point next{};
    std::string selected;
    int mode = -1;
    bool config{};
    bool settled{};
    std::jthread worker;
    void publish();
    void replace(std::shared_ptr<Metadata>);

public:
    Server(bool, int, const std::filesystem::path &database = {});
    bool running() const;
    void menu(bool, std::string, const SongDetails *, int);
    void begin(const play::Generation &);
    void sample(const play::Generation &);
    void edge(int, bool, int, bool);
    void clear();
};
} // namespace obs
