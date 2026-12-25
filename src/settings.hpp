#pragma once
#include "lane_view.hpp"
#include "presentation.hpp"
#include "turntable.hpp"
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_scancode.h>
#include <array>
#include <bitset>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>

namespace obs {
class Server;
}

namespace settings {
enum Action {
    Up,
    Down,
    Open,
    Parent,
    Start,
    Select,
    Leave,
    Key1,
    Key2,
    Key3,
    Key4,
    Key5,
    Key6,
    Key7,
    Scratch,
    Count
};

SDL_Scancode normalize(SDL_Scancode);
constexpr int SecondScratch = Count;

struct Pad {
    std::string guid;
    // Zero is unbound. SDL button indices are zero-based.
    std::array<int, SecondScratch + 1> buttons{};
    bool operator==(const Pad &) const = default;
    int action(int button) const;
};

struct InputFocus {
    SDL_WindowID window;
    bool active = false;

    bool accepts(const SDL_Event &event, Uint64 since) const {
        return active && event.common.timestamp >= since;
    }

    void observe(const SDL_Event &event) {
        if ((event.type == SDL_EVENT_WINDOW_FOCUS_LOST ||
             event.type == SDL_EVENT_WINDOW_FOCUS_GAINED) &&
            event.window.windowID == window) {
            active = event.type == SDL_EVENT_WINDOW_FOCUS_GAINED;
        }
    }
};

struct Device {
    std::string guid, name;
    std::unique_ptr<SDL_Joystick, decltype(&SDL_CloseJoystick)> handle{nullptr, SDL_CloseJoystick};
    void opened(Uint64 nowNs);
    Uint64 readyAt = 0; // SDL event time in nanoseconds.
    std::bitset<256> held, awaitingRelease;
    std::string button, axis;
};

// Owned and pumped by the main thread in both event loops.
struct Devices {
    std::map<SDL_JoystickID, Device> connected;
    std::set<std::string> ambiguous, disconnected;
    void add(SDL_JoystickID, std::string, std::string);
    void remove(SDL_JoystickID);
    SDL_JoystickID resolve(const std::string &, SDL_JoystickID) const;
};

struct Options {
    LaneView view{.gauge = 0};
    Pad pad;
    std::map<std::string, Calibration> calibrations;

    Calibration calibration() const {
        auto it = calibrations.find(pad.guid);
        return it == calibrations.end() ? Calibration{} : it->second;
    }

    std::array<SDL_Scancode, Count> keys{
        SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_RETURN, SDL_SCANCODE_BACKSPACE,
        SDL_SCANCODE_Q,  SDL_SCANCODE_W,    SDL_SCANCODE_ESCAPE, SDL_SCANCODE_Z,
        SDL_SCANCODE_S,  SDL_SCANCODE_X,    SDL_SCANCODE_D,      SDL_SCANCODE_C,
        SDL_SCANCODE_F,  SDL_SCANCODE_V,    SDL_SCANCODE_A};
    bool operator==(const Options &) const = default;
    presentation::Preferences display;
    bool visible = true;
    std::string sink;
    int bufferFrames = 256;
    bool overlay{};
    int port = 8765;
    int volume = 100, music = 100, keysound = 100, effects = 100;
    bool normalizeCharts = false;
    int &level(int id);
    int level(int id) const;
    std::string error() const;
    std::string label(int) const;
    std::string lanes() const;
    int lane(SDL_Scancode) const;
};

std::filesystem::path profile();
void save(const std::filesystem::path &, const Options &);

// Display order is independent of the binding slots.
enum Media {
    Volume = SecondScratch + 1,
    Music,
    Keysound,
    Effects,
    Normalize,
    Sink,
    Buffer,
    RetryAudio,
    Overlay,
    Port,
    Axis,
    Direction,
    Travel,
    Noise,
    Stop,
    Monitor,
    WindowMode,
    Resolution,
    Refresh,
    Sync,
    FrameLimit
};

struct Category {
    const char *name;
    std::span<const int> items;
};

std::span<const Category> categories(bool controller = false, bool audioPage = false,
                                     bool displayPage = false);
const char *caption(int item);

class Editor {
    std::filesystem::path file;
    std::optional<Options> draft;
    std::optional<std::string> original;
    size_t section = 0, row = 0;
    bool capture = false;
    std::string message;
    SDL_JoystickID chosen = 0, pending = 0;
    std::map<std::string, Pad> cache;
    void cycle();
    bool firstRun = false, guided = false, resetPending = false;
    bool browsed = false;
    std::array<Turntable, 16> learning{};
    enum class Edit { Value, Binding, Confirm };
    bool apply(Edit = Edit::Value);
    void finishBinding();
    void preselect();
    void startCapture();
    void close();

    struct {
        Turntable motion;
        int lastDirection = 0;
    } preview;

    void calibrate();

public:
    Options active;
    obs::Server *server{};
    int serverPort = 8765;
    bool serverEnabled{};
    std::array<std::string, 6> overlayInfo() const;
    bool editOverlay(SDL_Scancode);
    presentation::Manager screen;
    bool displayPage = false;
    Uint64 deadline{}, trialShownNs{};
    presentation::Preferences previous;
    void revert();
    void checkTrial();
    bool expire(Uint64 now);
    std::set<std::string> sinks;
    bool audioPage = false, retryAudio = false;
    std::string audioStatus, audioClock, audioDelay;
    Devices devices;
    bool controller = false;
    SDL_JoystickID current() const;

    int lastDirection() const {
        return preview.lastDirection;
    }

    bool acceptsAxis(const SDL_JoyAxisEvent &, bool focused) const;
    std::string monitor() const;
    std::string deviceName() const;
    // Positive press, negative release, zero for non-routing events.
    int joystick(const SDL_Event &, bool focused, bool selection = false);
    bool offerSetup() const;

    bool guiding() const {
        return guided;
    }

    bool resetting() const {
        return resetPending;
    }

    bool learningTurn() const {
        return controller && capture && (selected() == Scratch || selected() == SecondScratch);
    }

    std::string liveAction() const;
    std::string warning;
    explicit Editor(std::filesystem::path);

    bool open() const {
        return draft.has_value();
    }

    bool dirty() const {
        return draft && (*draft != active || pending != chosen);
    }

    bool capturing() const {
        return capture;
    }

    void saveActive();
    void remember(LaneView, bool bga);
    void blur();
    void press(SDL_Scancode, Uint64 timestamp = UINT64_MAX);

    size_t tab() const {
        return displayPage ? 8 : controller ? 5 + section : audioPage ? 4 : section;
    }

    void selectTab(size_t);
    void clickTab(float x, float y, int width, int height);

    size_t category() const {
        return section;
    }

    int selected() const {
        return categories(controller, audioPage, displayPage)[section].items[row];
    }

    const Options &values() const {
        return draft.value();
    }

    const std::string &status() const {
        return message.empty() ? (warning.empty() ? screen.notice : warning) : message;
    }

    std::string footer() const;
};
} // namespace settings
