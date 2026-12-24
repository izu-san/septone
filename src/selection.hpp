#pragma once
#include "skins.hpp"
#include "history.hpp"
#include "lane_view.hpp"
#include "score_target.hpp"
#include "sprite.hpp"
#include "text.hpp"
#include <array>
#include <chrono>
#include <cstdint>
#include <ctime>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Immutable after the render worker publishes its first frame. Microseconds.
struct SkinTiming {
    int64_t input{}, scene{}, fade{}, load{}, play{}, close{}, margin{};
};

constexpr int skinLamp(scoring::Lamp lamp) {
    constexpr int ids[] = {1, 3, 4, 5, 6, 7, 8, 9, 10, 2};
    return ids[static_cast<int>(lamp)];
}

struct SkinFrame {
    int64_t us{}, fade = -1, ready = -1, play = -1;
    int ex{}, combo{}, notes{}, maxCombo{}, gaugeType{};
    float gauge{};
    bool clear = false;
    int64_t inputStart = -1;
    // Direct Decide entry can retain chart data without a selected song bar.
    bool retained = false;
    int lamp{}, bestLamp{}, bpm{}, remaining{}, grade = -1;
    bool unsaved{}, failed{}, adjusting{};
    int64_t judgment = -1;
    std::array<int, 6> counts{};
    // Event times use microseconds plus one so zero can mean inactive.
    // Bombs use the scene clock at publication. Only input times need
    // translation from song to scene time on the render thread.
    std::array<int64_t, 8> bombs{}, presses{}, releases{};
    double progress{};
    int early{}, late{}, speed{}, laneDuration = -1;
    std::array<int, 8> layout{};
    int64_t rhythm = -1, ended = -1, maximum{}, fullCombo{};
    bool fast{}, scratch{};
    std::array<int, 6> fastCounts{};
    std::array<int64_t, 8> holds{};

    struct Statistics {
        int64_t absoluteUs{}, samples{}, sumMs{}, squaresMs{};
    } statistics;

    bool restarted{}, autoplay{}, playback{};
    unsigned slots{}, saved{};
    // Fast playback can move the play origin before scene entry.
    bool shiftedPlay{};

    bool playing() const {
        return shiftedPlay || play >= 0;
    }
};

struct Element {
    std::string id;
    float x, y, w, h;
    std::string text, path;
    float sx, sy, sw, sh;
    bool selected;
    TextStyle style;
    int angle{}, center{}, blend{};
    bool filter{};
    SDL_FRect clip{};
    SDL_Color tint{255, 255, 255, 255}; // Independent of the optional row label.
    // Skin traces round the interpolated color. Vertex packing truncates it.
    std::optional<SDL_Color> vertex;
    int graph{};
    bool fit{};
    float range{}, position{};
    int action{};

    SDL_FPoint pivot() const {
        int key = center >= 1 && center <= 9 ? center - 1 : 4;
        return {(key % 3) * .5f, 1.f - (key / 3) * .5f};
    }
};

// Negative best values indicate unavailable history. Zero is a real score.
struct ResultScores {
    int64_t ex = 0, bp = 0, bestEx = -1, bestBp = -1;
    int bestLamp{}, breaks{};
    int64_t bestCombo = -1;
};

struct TempoGraph {
    struct Step {
        int64_t ms;
        double height;
        uint32_t color;
    };

    int64_t duration{};
    std::vector<Step> steps;
    skin::Sheet raster(int width, int height) const;
};

struct SongDetails {
    std::shared_ptr<const skin::Sheet> stage, distribution;
    std::shared_ptr<const TempoGraph> tempo;
    int level{}, difficulty{}, peak{}, average{}, ending{};
    int notes{}, seconds{}, rank{}, minimum{}, maximum{}, mainBpm{}, total{};
    std::array<int, 4> types{};
    std::string title, subtitle, artist, subartist, genre, tableLabel;
    int chartDifficulty{};
    void loadStage(const bms::Chart &, const std::filesystem::path &);
    explicit SongDetails(const bms::Chart &, bool graphs = true);
};

struct SongRecord {
    int lamp = 0;
    int64_t ex = -1, bp = -1, plays = 0, clears = 0;
    std::array<int64_t, 6> counts{};
    std::optional<SongDetails> details;
    bool available{};
    int64_t combo = -1, early = -1, late = -1;
    unsigned slots{};
    int selectedSlot = -1;
};

struct ConfirmedChart {
    bool operator==(const ConfirmedChart &) const = default;
    std::filesystem::path path;
    std::string digest;
};

struct BarSummary {
    ConfirmedChart row;
    int lamp{}, level = -1, difficulty{};
    bool available{}, holds{};
};

// Initialize a snapshot without evaluating intermediate folders at time zero.
struct SelectionStart {
    int64_t us{};
    unsigned folderDepth{};
    int64_t barMovedUs{};
    std::optional<std::time_t> utcEpoch;

    // In-memory index for snapshots without filesystem identities, in TSV order.
    struct Entry {
        std::optional<SongDetails> details;
        bool fresh{};
        SongRecord score;
    };

    std::vector<Entry> catalog;
    std::vector<std::string> containerPaths;
    // Offline capture may need the scene entry tick before any callbacks run.
    bool deferFirstSample{};
    // Use the reference integer draws for reproducible offline result artwork.
    std::optional<uint32_t> decorationSeed;
    // Borrowed only during construction.
    skins::Header *header{};
    const skins::Values *values{};
    int expectedType = -1;
    bool inspect{};
};

// One owner thread per VM. Items live until the next evaluation.
class Selection {
public:
    explicit Selection(const std::filesystem::path &entry, const std::filesystem::path &tables = {},
                       ResultScores = {}, SelectionStart = {});
    ~Selection();
    SkinTiming timing;
    std::filesystem::path tableFile;
    std::optional<history::Match> rival;
    ScoreTarget target;
    bool rivalsAvailable{};
    std::string rivalName;
    int rivalBest = -1;
    SongRecord record;
    // Offline snapshots can publish newly loaded artwork between samples.
    std::vector<SelectionStart::Entry> catalog;

    // Optional observer for top-level destination dispatch. Render primitives
    // (including nested bar children and individual digits) remain in items().
    struct Dispatch {
        std::string id, value, path;
        std::array<float, 4> box;
        std::array<int, 4> rgba;
        std::vector<float> cells;
    };

    std::optional<std::vector<Dispatch>> trace;

    const auto &media() const {
        return displayed;
    }

    std::vector<ConfirmedChart> neighbors;
    std::vector<BarSummary> summaries;
    unsigned generation{};
    std::optional<history::Totals> totals;
    std::optional<SDL_FPoint> pointer;
    // A script failure is terminal. Discard the preview if move throws.
    void move(int step);
    enum class Navigation { None, Open, Back };
    void sample(SkinFrame, int panel = 0, settings::LaneView = {}, bool visible = true,
                int step = 0, Navigation navigation = Navigation::None);
    static constexpr int OpenBar = 1, CloseBar = 2;
    int click(float x, float y, bool right = false);
    void panel(int number, const settings::LaneView &, bool bga);
    void open();
    std::string tableLabel() const;
    void resume(settings::LaneView, bool visible);
    void back();
    void save() const;

    const auto &highlighted() const {
        return row;
    }

    const auto &courseVersion() const {
        return courseId;
    }

    const auto &confirmedCourse() const {
        return selectedCourse;
    }

    const auto &confirmed() const {
        return selectedChart;
    }

    bool visible(const std::string &id) const;

    int folderDepth() const {
        return depth;
    }

    bool folder() const {
        return directory;
    }

    const std::vector<std::string> &gameSheets() const;

    const auto &items() const {
        return elements;
    }

    [[nodiscard]] int64_t frameTimeUs() const {
        return frame.us;
    }

    const auto &title() const {
        return current;
    }

    float width() const {
        return w;
    }

    float height() const {
        return h;
    }

private:
    void update(int step, const char *action, int panel = 0, float x = 0, float y = 0,
                bool right = false, bool sampled = false);
    SkinFrame frame;
    std::optional<std::time_t> utcEpoch;
    std::vector<std::string> containerPaths;
    std::optional<SongDetails> displayed;
    int activePanel{}, event{};
    settings::LaneView view;
    bool bga = true;
    struct Script;
    std::unique_ptr<Script> script;
    std::vector<Element> elements;
    std::string current, cursor;
    std::filesystem::path cursorFile;
    std::string selectedCourse, courseId;
    std::optional<ConfirmedChart> selectedChart, row;
    int depth = 0;
    bool directory = false;
    float w, h;
    std::chrono::steady_clock::time_point epoch = std::chrono::steady_clock::now();
};
