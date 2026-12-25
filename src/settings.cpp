#include "diagnostics.hpp"
#include "settings.hpp"
#include "storage.hpp"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <sstream>

namespace settings {
namespace fs = std::filesystem;

namespace {
constexpr int select = 1, game = 2, result = 4;

struct Field {
    const char *name;
    int contexts;
};

constexpr Field fields[] = {{"Move up", select},
                            {"Move down", select},
                            {"Open", select},
                            {"Parent folder", select},
                            {"START", select | game | result},
                            {"SELECT", select | game | result},
                            {"Leave song", game | result},
                            {"Key 1", game},
                            {"Key 2", game},
                            {"Key 3", game},
                            {"Key 4", game},
                            {"Key 5", game},
                            {"Key 6", game},
                            {"Key 7", game},
                            {"Scratch", game},
                            {"Scratch 2", game},

                            {"Master volume", 0},
                            {"Music", 0},
                            {"Keysounds", 0},
                            {"Effects", 0},
                            {"Normalize charts", 0},
                            {"Output", 0},
                            {"Request", 0},
                            {"Reconnect", 0},
                            {"OBS overlay", 0},
                            {"OBS port", 0},
                            {"Axis", 0},
                            {"Direction", 0},
                            {"Travel (counts)", 0},
                            {"Noise (counts)", 0},
                            {"Stop (ms)", 0},
                            {"Monitor", 0},
                            {"Mode", 0},
                            {"Resolution", 0},
                            {"Refresh", 0},
                            {"VSync", 0},
                            {"FPS cap", 0}};
constexpr std::array travels{128, 256, 512, 1024, 2048};
constexpr std::array noises{0, 16, 32, 64};
constexpr std::array stops{50, 100, 150, 200};

bool validGuid(const std::string &id) {
    return id.size() == 32 && id.find_first_not_of("0123456789abcdef") == std::string::npos &&
           id.find_first_not_of('0') != std::string::npos;
}

static_assert(std::size(fields) == FrameLimit + 1);
constexpr int selectionItems[] = {Up, Down, Open, Parent};
constexpr int playItems[] = {Key1, Key2, Key3, Key4, Key5, Key6, Key7, Scratch};
constexpr int commands[] = {Start, Select, Leave};
constexpr int media[] = {Volume, Music, Keysound, Effects, Normalize};
constexpr int audioItems[] = {Sink, Buffer, RetryAudio, Overlay, Port};
constexpr Category groups[] = {{"Song selection", selectionItems},
                               {"Play keys", playItems},
                               {"Commands", commands},
                               {"Playback", media}};
constexpr int systemButtons[] = {Start, Select};
constexpr int padItems[] = {Key1, Key2, Key3, Key4, Key5, Key6, Key7, Scratch, SecondScratch};
constexpr int turntable[] = {Axis, Direction, Travel, Noise, Stop};
constexpr Category padGroups[] = {{"System buttons", systemButtons},
                                  {"Play keys", padItems},

                                  {"Turntable", turntable}};

std::string name(SDL_Scancode code) {
    if (code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_Z) {
        return std::string(1, 'A' + code - SDL_SCANCODE_A);
    }

    if (code >= SDL_SCANCODE_1 && code <= SDL_SCANCODE_0) {
        return std::to_string((code - SDL_SCANCODE_1 + 1) % 10);
    }

    switch (code) {
    case SDL_SCANCODE_UP:
        return "Up";
    case SDL_SCANCODE_DOWN:
        return "Down";
    case SDL_SCANCODE_LEFT:
        return "Left";
    case SDL_SCANCODE_RIGHT:
        return "Right";
    case SDL_SCANCODE_RETURN:
        return "Enter";
    case SDL_SCANCODE_ESCAPE:
        return "Esc";
    case SDL_SCANCODE_BACKSPACE:
        return "Bksp";
    case SDL_SCANCODE_SPACE:
        return "Space";
    default:
        return {};
    }
}

constexpr std::string_view marker = "settings ";

constexpr size_t profileLimit = 2048;

Options parse(std::string_view raw) {
    if (!raw.starts_with(marker)) {
        throw std::runtime_error("Unknown settings format");
    }

    raw.remove_prefix(marker.size());
    if (raw.find_first_not_of("0123456789abcdef \t\n\r\v\f") != std::string_view::npos) {
        throw std::runtime_error("Expected decimal fields");
    }

    std::istringstream in{std::string(raw)};
    in.imbue(std::locale::classic());
    Options o;
    for (auto &key : o.keys) {
        int value;
        if (!(in >> value) || value < 0 || value >= SDL_SCANCODE_COUNT ||
            name(SDL_Scancode(value)).empty()) {
            throw std::runtime_error("Invalid scancode");
        }

        key = SDL_Scancode(value);
    }
    bool mapped;
    if (!(in >> o.visible >> o.volume >> mapped)) {
        throw std::runtime_error("Invalid settings");
    }

    if (mapped) {
        if (!std::isspace(in.peek()) || !(in >> o.pad.guid)) {
            throw std::runtime_error("Missing device");
        }

        for (auto &button : o.pad.buttons) {
            if (!(in >> button)) {
                throw std::runtime_error("Invalid button");
            }
        }
    }
    {
        int count;
        if (!(in >> count) || count < 0 || count > 16) {
            throw std::runtime_error("Invalid calibration count");
        }

        for (int i = 0; i < count; ++i) {
            std::string guid;
            Calibration c;
            if (!std::isspace(in.peek()) ||
                !(in >> guid >> c.axis >> c.inverted >> c.travel >> c.noise >> c.stopMs) ||
                !o.calibrations.emplace(guid, c).second) {
                throw std::runtime_error("Invalid calibration record");
            }
        }
    }

    auto &d = o.display;
    if (!(in >> d.monitor >> d.mode >> d.size.w >> d.size.h >> d.size.rate >> d.sync >> d.cap)) {
        throw std::runtime_error("Invalid display");
    }

    auto &v = o.view;
    int mode, assist;
    if (!(in >> mode >> v.duration >> v.cover >> v.lift >> v.sudden >> v.lifted >> v.gauge >>
          v.shift >> v.fix >> v.speed)) {
        throw std::runtime_error("Invalid play options");
    }

    int offset;
    if (!(in >> assist >> offset >> v.autoTiming >> v.autoBga >> v.bottom) || offset < 0 ||
        offset > 1000) {
        throw std::runtime_error("Invalid assist options");
    }

    v.mode = bms::Mode(mode);
    v.assist = play::Assist(assist);
    v.offset = offset - 500;
    {
        std::string encoded;
        if (!(in >> o.bufferFrames >> encoded) || encoded.size() % 2 ||
            !encoded.starts_with("00")) {
            throw std::runtime_error("Invalid audio request");
        }

        auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
        for (size_t i = 2; i < encoded.size(); i += 2) {
            o.sink += char(16 * digit(encoded[i]) + digit(encoded[i + 1]));
        }
    }

    if (!(in >> std::ws).eof()) {
        std::string tag;
        if (!(in >> tag >> o.music >> o.keysound >> o.effects >> o.normalizeCharts) ||
            tag != "fade") {
            throw std::runtime_error("Invalid mixer settings");
        }
    }
    if (!(in >> std::ws).eof()) {
        std::string tag;
        std::string port;
        if (!(in >> tag >> o.overlay >> port) || tag != "feed") {
            throw std::runtime_error("Invalid OBS settings");
        }
        const auto end = port.data() + port.size();
        auto [ptr, ec] = std::from_chars(port.data(), end, o.port);
        if (ptr != end || ec != std::errc{} || o.port < 1024 || o.port > 65535) {
            std::fprintf(stderr, "Invalid OBS port. Using 8765.\n");
            o.port = 8765;
        }
    }
    if (!(in >> std::ws).eof() || !o.error().empty()) {
        throw std::runtime_error("Invalid settings");
    }

    return o;
}
} // namespace

std::span<const Category> categories(bool controller, bool audioPage, bool displayPage) {
    static constexpr int video[] = {Monitor, WindowMode, Resolution, Refresh, Sync, FrameLimit};
    static constexpr Category pages[] = {{"Display", video}};
    if (displayPage) {
        return pages;
    }

    static constexpr Category outputs[] = {{"Audio", audioItems}};
    if (audioPage) {
        return outputs;
    }

    if (controller) {
        return padGroups;
    }

    return groups;
}

int Pad::action(int button) const {
    for (int i = 0; i <= SecondScratch; i++) {
        if (button && buttons[i] == button) {
            return i;
        }
    }

    return -1;
}

const char *caption(int item) {
    return fields[item].name;
}

SDL_Scancode normalize(SDL_Scancode code) {
    return code == SDL_SCANCODE_KP_ENTER ? SDL_SCANCODE_RETURN : code;
}

std::string Options::error() const {
    if (!display.valid()) {
        return "Invalid display settings";
    }

    if (calibrations.size() > 16) {
        return "Limit of 16 devices. Reset a calibration.";
    }

    for (auto &[guid, c] : calibrations) {
        if (!validGuid(guid) || c.axis < 0 || c.axis > 16 ||
            !std::ranges::contains(travels, c.travel) || !std::ranges::contains(noises, c.noise) ||
            !std::ranges::contains(stops, c.stopMs)) {
            return "Invalid calibration";
        }
    }

    if (!pad.guid.empty() && !validGuid(pad.guid)) {
        return "Invalid device";
    }

    for (int i = 0; i <= SecondScratch; i++) {
        int b = pad.buttons[i];
        if (!b) {
            continue;
        }

        if (pad.guid.empty() || b < 1 || b > 256 || i < Start || i == Leave) {
            return "Invalid button";
        }

        for (int j = 0; j < i; j++) {
            if (pad.buttons[j] == b) {
                return std::string("Button conflict - ") + caption(j) + " and " + caption(i);
            }
        }
    }

    if (!play::valid(view.assist) || view.offset < -500 || view.offset > 500 ||
        !bms::valid(view.mode) || view.gauge < 0 || view.bottom < 0 || view.bottom > 2 ||
        view.gauge > 5 || view.shift < 0 || view.shift > 4 || view.fix < 0 || view.fix > 4 ||
        view.speed < 1 || view.speed > 2000 || view.duration < 1 || view.duration > 10000 ||
        view.cover < 0 || view.cover > 1000 || view.lift < 0 || view.lift > 1000) {
        return "Invalid lane settings";
    }

    if ((bufferFrames != 64 && bufferFrames != 128 && bufferFrames != 256 && bufferFrames != 512) ||
        sink.size() > 255 ||
        std::ranges::any_of(sink, [](unsigned char c) { return c < 32 || c == 127; })) {
        return "Invalid audio request";
    }

    const char *cursor = sink.c_str();
    while (*cursor) {
        if (SDL_StepUTF8(&cursor, nullptr) == 0xfffd) {
            return "Invalid output name";
        }
    }

    if (port < 1024 || port > 65535) {
        return "Invalid OBS port";
    }
    for (int value : {volume, music, keysound, effects}) {
        if (value < 0 || value > 100 || value % 10) {
            return "Invalid volume";
        }
    }

    for (int i = 0; i < Count; ++i) {
        if (label(i).empty()) {
            return "Unsupported key";
        }

        for (int j = 0; j < i; ++j) {
            if (keys[i] == keys[j] && (fields[i].contexts & fields[j].contexts)) {
                return std::string("Conflict - ") + fields[j].name + " and " + fields[i].name;
            }
        }
    }

    return {};
}

std::string Options::label(int i) const {
    return name(keys.at(i));
}

std::string Options::lanes() const {
    std::string out;
    for (int i = Key1; i < Scratch; ++i) {
        out += label(i) + " ";
    }

    return out + "+ " + label(Scratch) + " scratch";
}

int Options::lane(SDL_Scancode code) const {
    for (int i = Key1; i <= Scratch; ++i) {
        if (keys[i] == normalize(code)) {
            return i - Key1;
        }
    }

    return -1;
}

fs::path profile() {
    auto base = storage::configHome();
    return base.empty() ? fs::path{} : base / "septone/settings.conf";
}

static std::string encode(const Options &o) {
    if (auto error = o.error(); !error.empty()) {
        throw std::runtime_error(error);
    }

    std::string data(marker);
    for (auto k : o.keys) {
        data += std::to_string(k) + " ";
    }
    data += std::to_string(o.visible) + " " + std::to_string(o.volume);
    data += o.pad.guid.empty() ? " 0" : " 1";
    if (!o.pad.guid.empty()) {
        data += " " + o.pad.guid;
        for (int i = 0; i <= SecondScratch; ++i) {
            data += " " + std::to_string(o.pad.buttons[i]);
        }
    }
    {
        data += " " + std::to_string(o.calibrations.size());
        for (auto &[id, c] : o.calibrations) {
            data += " " + id + " " + std::to_string(c.axis) + " " + std::to_string(c.inverted) +
                    " " + std::to_string(c.travel) + " " + std::to_string(c.noise) + " " +
                    std::to_string(c.stopMs);
        }
    }

    auto &d = o.display;
    data += " " + std::to_string(d.monitor);
    for (int value : {d.mode, d.size.w, d.size.h, d.size.rate, int(d.sync), d.cap}) {
        data += " " + std::to_string(value);
    }

    auto &v = o.view;
    for (int value : {std::to_underlying(v.mode), v.duration, v.cover, v.lift, int(v.sudden),
                      int(v.lifted), v.gauge, v.shift, v.fix, v.speed, std::to_underlying(v.assist),
                      v.offset + 500, int(v.autoTiming), int(v.autoBga), v.bottom}) {
        data += " " + std::to_string(value);
    }
    {
        data += " " + std::to_string(o.bufferFrames) + " 00";
        constexpr char hex[] = "0123456789abcdef";
        for (unsigned char c : o.sink) {
            data += hex[c >> 4];
            data += hex[c % 16];
        }
    }
    if (o.overlay || o.port != 8765 || o.music != 100 || o.keysound != 100 || o.effects != 100 ||
        o.normalizeCharts) {
        data += " fade " + std::to_string(o.music) + " " + std::to_string(o.keysound) + " " +
                std::to_string(o.effects) + " " + std::to_string(o.normalizeCharts);
    }
    if (o.overlay || o.port != 8765) {
        data += " feed " + std::to_string(o.overlay) + " " + std::to_string(o.port);
    }
    data += "\n";
    if (data.size() > profileLimit) {
        throw std::runtime_error("Settings too large");
    }

    return data;
}

static void commit(const fs::path &file, const Options &o, storage::Snapshot &original) {
    auto data = encode(o);
    fs::create_directories(file.parent_path());
    storage::replace(file, data, [&] {
        if (storage::snapshot(file, profileLimit) != original) {
            throw std::runtime_error("Settings changed");
        }
    });
    original = std::move(data);
}

void save(const fs::path &file, const Options &o) {
    auto original = storage::snapshot(file, profileLimit);
    if (original) {
        parse(*original);
    }
    commit(file, o, original);
}

Editor::Editor(fs::path path) : file(std::move(path)) {
    try {
        original = storage::snapshot(file, profileLimit);
        firstRun = !original;
        if (original) {
            active = parse(*original);
        }
    } catch (const std::exception &e) {
        std::fprintf(stderr, "Settings: %s\n", e.what());
        diagnostics::record("warn startup settings_invalid_using_defaults");
        warning = "Defaults in use. Move settings.conf aside and restart to save.";
    }
}

void Editor::calibrate() {
    preview = {};
    auto &id = draft->pad.guid;
    auto c = draft->calibration();
    auto next = [](auto &choices, int value) {
        auto it = std::ranges::find(choices, value);
        return it == choices.end() - 1 ? choices.front() : *std::next(it);
    };
    switch (selected()) {
    case Axis:
        c.axis = (c.axis + 1) % 17;
        break;
    case Direction:
        c.inverted = !c.inverted;
        break;
    case Travel:
        c.travel = next(travels, c.travel);
        break;
    case Noise:
        c.noise = next(noises, c.noise);
        break;
    case Stop:
        c.stopMs = next(stops, c.stopMs);
        break;
    }

    if (c == Calibration{}) {
        draft->calibrations.erase(id);
    } else {
        draft->calibrations[id] = c;
    }
}

bool Editor::apply(Edit edit) {
    if (!warning.empty() || !draft->error().empty()) {
        return false;
    }

    if (edit != Edit::Confirm && resetPending) {
        return false;
    }
    // Calibration belongs to a model. Editing it does not enable that device.
    Options candidate = *draft;
    if (edit != Edit::Confirm) {
        candidate.display = active.display;
    } else if (!deadline && (candidate.display != active.display ||
                             (displayPage && candidate.display != screen.live))) {
        previous = screen.live;
        if (!screen.apply(candidate.display)) {
            return false;
        }

        trialShownNs = 0;
        deadline = SDL_GetTicks() + 15000;
        return false;
    }

    bool includePad = edit != Edit::Value;
    if (!includePad) {
        candidate.pad = active.pad;
    }

    try {
        commit(file, candidate, original);
        deadline = 0;
        retryAudio |=
            active.sink != candidate.sink || active.bufferFrames != candidate.bufferFrames;
        active = std::move(candidate);
        if (includePad) {
            chosen = pending;
        }
        firstRun = false;
        message.clear();
        return true;
    } catch (const std::exception &) {
        revert();
        message = "Save failed. F10 retries. If settings.conf changed, restart.";
        return false;
    }
}

void Editor::checkTrial() {
    if (deadline && (!screen.notice.empty() || screen.live != draft->display)) {
        deadline = 0;
        screen.restorePacing(previous);
    }
}

void Editor::revert() {
    if (deadline) {
        deadline = 0;
        if (!screen.apply(previous)) {
            screen.restorePacing(previous);
        }
    }
}

bool Editor::expire(Uint64 now) {
    if (!deadline || now < deadline) {
        return false;
    }

    revert();
    message = "Display reverted. F10 retries.";
    return true;
}

void Editor::close() {
    blur();
    draft.reset();
    resetPending = false;
}

void Editor::startCapture() {
    capture = true;
    learning = {};
}

void Editor::finishBinding() {
    capture = false;
    if (!apply(Edit::Binding)) {
        guided = false;
        return;
    }

    if (guided &&
        (selected() == SecondScratch || (selected() == Scratch && active.calibration().axis))) {
        close();
        return;
    }

    if (++row == categories(true)[section].items.size()) {
        ++section;
        row = 0;
    }

    if (guided) {
        startCapture();
    }
}

void Editor::blur() {
    guided = false;
    learning = {};
    preview = {};
    capture = false;
    message.clear();
}

void Editor::selectTab(size_t index) {
    if (!draft || capture || deadline || index >= 9) {
        return;
    }

    displayPage = index == 8;
    bool enterController = !controller && index >= 5 && !displayPage;
    controller = index >= 5 && !displayPage;
    audioPage = index == 4;
    section = controller ? index - 5 : (audioPage || displayPage) ? 0 : index;
    row = 0;
    if (enterController) {
        preselect();
    }
}

void Editor::clickTab(float x, float y, int width, int height) {
    if (width <= 0 || height <= 0) {
        return;
    }

    double scale = std::min(width / 960., height / 540.);
    double u = (x - width / 2.) / scale + 480, v = (y - height / 2.) / scale + 270;
    if (u >= 14 && u < 196 && v >= 113 && v < 464) {
        selectTab(size_t((v - 113) / 39));
    }
}

void Editor::press(SDL_Scancode code, Uint64 timestamp) {
    code = normalize(code);
    if (deadline) {
        if (expire(SDL_GetTicks())) {
            return;
        }

        if (code == SDL_SCANCODE_ESCAPE) {
            revert();
        } else if (code == SDL_SCANCODE_F10 && timestamp > trialShownNs && apply(Edit::Confirm)) {
            close();
        }

        return;
    }

    message.clear();
    if (!draft) {
        if (code == SDL_SCANCODE_F2) {
            preview = {};
            draft = active;
            pending = chosen;
            browsed = false;
            cache.clear();
            controller = false;
            displayPage = audioPage = false;
            for (auto &[_, device] : devices.connected) {
                device.button.clear();
                device.axis.clear();
            }
            section = row = 0;
        }

        return;
    }

    if (capture) {
        if (code == SDL_SCANCODE_F2) {
            blur();
        } else if (controller && code == SDL_SCANCODE_ESCAPE) {
            close();
        } else if (controller) {
            return;
        } else if (name(code).empty()) {
            message = "Unsupported key";
        } else {
            draft->keys[selected()] = code;
            capture = false;
            apply();
        }

        return;
    }

    if (audioPage && editOverlay(code)) {
        return;
    }
    auto sections = categories(controller, audioPage, displayPage);
    auto n = sections.size();
    switch (code) {
    case SDL_SCANCODE_ESCAPE:
        close();
        break;
    case SDL_SCANCODE_LEFT:
    case SDL_SCANCODE_RIGHT:
        selectTab((tab() + (code == SDL_SCANCODE_LEFT ? 8 : 1)) % 9);
        break;
    case SDL_SCANCODE_UP:
        if (!row) {
            section = (section + n - 1) % n;
            row = sections[section].items.size();
        }
        --row;
        break;
    case SDL_SCANCODE_DOWN:
        if (++row == sections[section].items.size()) {
            section = (section + 1) % n;
            row = 0;
        }
        break;
    case SDL_SCANCODE_F3:
        selectTab(controller ? 0 : 5);
        break;
    case SDL_SCANCODE_TAB:
        if (controller) {
            browsed = true;
            cycle();
        }
        break;
    case SDL_SCANCODE_DELETE:
        if (controller && current()) {
            if (selected() >= Axis) {
                draft->calibrations.erase(draft->pad.guid);
                preview = {};
                apply();
            } else if (draft->pad.buttons[selected()]) {
                draft->pad.buttons[selected()] = 0;
                if (current() == devices.resolve(active.pad.guid, chosen)) {
                    apply(Edit::Binding);
                } else {
                    message = "F10 switches controllers and applies the deletion.";
                }
            }
        }
        break;
    case SDL_SCANCODE_F5:
        cache.clear();
        pending = 0;
        preview = {};
        draft.emplace();
        resetPending = true;
        browsed = true;
        break;
    case SDL_SCANCODE_RETURN:
        if (controller && !current()) {
            message = "Use Tab to choose a connected device.";
        } else if (displayPage) {
            screen.cycle(draft->display, selected());
        } else if (selected() >= Axis) {
            calibrate();
            apply();
        } else if (selected() == Sink) {
            auto it = sinks.find(draft->sink);
            if (draft->sink.empty()) {
                it = sinks.begin();
            } else if (it != sinks.end()) {
                ++it;
            }
            draft->sink = it == sinks.end() ? "" : *it;
            apply();
        } else if (selected() == Buffer) {
            draft->bufferFrames = draft->bufferFrames == 512 ? 64 : draft->bufferFrames * 2;
            apply();
        } else if (selected() == RetryAudio) {
            retryAudio = true;
        } else if (selected() == Normalize) {
            draft->normalizeCharts = !draft->normalizeCharts;
            apply();
        } else if (selected() >= Volume && selected() <= Effects) {
            auto &level = draft->level(selected());
            level = level ? level - 10 : 100;
            apply();
        } else {
            startCapture();
        }
        break;
    case SDL_SCANCODE_F10:
        if (apply(Edit::Confirm)) {
            close();
        }
        break;
    default:
        break;
    }
}

void Editor::remember(LaneView view, bool bga) {
    if (active.view == view && active.visible == bga) {
        return;
    }

    active.visible = bga;
    active.view = view;
    saveActive();
}

int &Options::level(int id) {
    switch (id) {
    case Music:
        return music;
    case Keysound:
        return keysound;
    case Effects:
        return effects;
    default:
        return volume;
    }
}

int Options::level(int id) const {
    return id == Music ? music : id == Keysound ? keysound : id == Effects ? effects : volume;
}

void Editor::saveActive() {
    if (!warning.empty() || file.empty()) {
        return;
    }

    try {
        commit(file, active, original);
        message.clear();
        firstRun = false;
    } catch (const std::exception &) {
        message = "Could not save play options. If settings.conf changed, restart.";
    }
}

std::string Editor::footer() const {
    if (!warning.empty()) {
        return "F2 Settings    " + warning;
    }

    if (!message.empty()) {
        return message;
    }

    if (offerSetup()) {
        return "Press a controller button to set up your deck";
    }

    if (active.pad.guid.empty() && !devices.connected.empty()) {
        return "F2   Controller    Choose a controller and assign buttons";
    }

    if (!active.pad.guid.empty() && !current()) {
        return "Controller unavailable. Choose a device in F2 settings.";
    }

    if (!active.pad.guid.empty() && (!active.pad.buttons[Start] || !active.pad.buttons[Select])) {
        return "F2 Settings    Bind START and SELECT in Controller > System "
               "buttons";
    }

    if (!active.pad.guid.empty() &&
        (!active.pad.buttons[Key1] ||
         (!active.calibration().axis &&
          !(active.pad.buttons[Scratch] && active.pad.buttons[SecondScratch])))) {
        return "F2   Controller keys    Assign Key 1 and turn the platter on "
               "Scratch";
    }

    return {};
}
} // namespace settings
