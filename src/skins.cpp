#include "skins.hpp"
#include "launch.hpp"
#include "preview_renderer.hpp"
#include "prism.hpp"
#include "selection.hpp"
#include <algorithm>
#include <charconv>
#include <fstream>
#include <nlohmann/json.hpp>
#include <unistd.h>

namespace skins {
namespace fs = std::filesystem;

namespace {
constexpr std::array types{5, 6, 0, 7, 15};
constexpr std::array names{"Selection", "Decide", "Seven-key play", "Result",
                           "Course result"};
constexpr size_t limit = 1 << 20;

std::string bytes(const fs::path &file) {
    if (file.empty())
        throw std::runtime_error("No configuration directory");
    auto status = fs::symlink_status(file);
    if (!fs::exists(status))
        return {};
    if (!fs::is_regular_file(status) || fs::file_size(file) > limit)
        throw std::runtime_error("Invalid skins.json");
    std::ifstream in(file);
    std::string data(limit + 1, '\0');
    in.read(data.data(), data.size());
    if (!in.eof() || in.bad() || !in.gcount())
        throw std::runtime_error("Cannot read skins.json");
    data.resize(in.gcount());
    return data;
}

// Preserve arbitrary filesystem and legacy header bytes through UTF-8 JSON.
std::string escape(const std::string &raw) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (unsigned char c : raw) {
        if (c < 128 && c != '%')
            result += c;
        else {
            result += '%';
            result += hex[c >> 4];
            result += hex[c & 15];
        }
    }
    return result;
}

std::string unescape(const std::string &stored) {
    std::string raw;
    for (size_t i = 0; i < stored.size(); ++i) {
        if (stored[i] != '%') {
            raw += stored[i];
            continue;
        }
        auto begin = stored.data() + i + 1;
        unsigned char c{};
        if (stored.size() - i < 3 ||
            std::from_chars(begin, begin + 2, c, 16).ptr != begin + 2)
            throw std::runtime_error("Invalid skin escape");
        raw += c;
        i += 2;
    }
    return raw;
}

Profile convert(const Profile &source,
                std::string (*transform)(const std::string &)) {
    Profile result;
    std::ranges::transform(source.entries, result.entries.begin(), transform);
    for (auto &[path, fields] : source.values) {
        auto &values = result.values[transform(path)];
        for (auto &[key, value] : fields)
            values.emplace(transform(key), transform(value));
    }
    return result;
}

// Convert legacy labels for display only. Keep original bytes for identity.
std::string display(const std::string &label) {
    const char *cursor = label.c_str();
    while (*cursor) {
        if (SDL_StepUTF8(&cursor, nullptr) != SDL_INVALID_UNICODE_CODEPOINT)
            continue;
        std::unique_ptr<char, decltype(&SDL_free)> converted(
            SDL_iconv_string("UTF-8", "CP932", label.c_str(), label.size() + 1),
            SDL_free);
        return converted ? converted.get() : escape(label);
    }
    return label;
}

std::string encode(const Profile &source) {
    auto profile = convert(source, escape);
    return nlohmann::json{{"entries", profile.entries},
                          {"values", profile.values}}
        .dump();
}

void writeProfile(const fs::path &file, const std::string &original,
                  const Profile &profile) {
    auto data = encode(profile);
    if (data.size() > limit)
        throw std::runtime_error("Too many settings");
    fs::create_directories(file.parent_path());
    auto temp = file.string() + ".XXXXXX";
    int fd = mkstemp(temp.data());
    if (fd < 0)
        throw std::runtime_error("Cannot create skin profile");
    bool ok = write(fd, data.data(), data.size()) == ssize_t(data.size()) &&
              fsync(fd) == 0;
    try {
        if (close(fd) != 0 || !ok || bytes(file) != original ||
            (!original.empty() && access(file.c_str(), W_OK) != 0) ||
            rename(temp.c_str(), file.c_str()) != 0)
            throw std::runtime_error("Cannot commit skin profile");
    } catch (...) {
        unlink(temp.c_str());
        throw;
    }
}

SkinFrame sample(int phase) {
    SkinFrame f;
    if (phase == 1)
        return f;
    f.us = 2500000;
    f.ready = 0;
    f.play = 1000000;
    f.grade = 0;
    f.judgment = 2460000;
    f.bombs[2] = f.presses[2] = f.judgment + 1;
    f.notes = 500;
    f.ex = 840;
    f.counts = {400, 40, 10, 4, 2, 1};
    f.combo = f.maxCombo = 125;
    f.clear = phase == 0;
    f.failed = !f.clear;
    f.lamp = f.clear ? 5 : 1;
    f.gauge = f.clear ? 90 : 20;
    f.bpm = 160;
    f.progress = .6;
    f.inputStart = 0;
    return f;
}

void cycle(std::string &value, const std::vector<std::string> &items,
           int step) {
    int n = items.size();
    int index = std::ranges::find(items, value) - items.begin();
    value = items[(index + n + step) % n];
}
}

void Field::change(int step) {
    if (!choices.empty())
        cycle(value, choices, step);
    else {
        int current = 0;
        std::from_chars(value.data(), value.data() + value.size(), current);
        value = std::to_string(
            std::clamp(int64_t(current) + step, int64_t(-999), int64_t(999)));
    }
}

std::string Set::read(const fs::path &file) {
    auto data = bytes(file);
    Profile next{};
    if (!data.empty()) {
        auto json = nlohmann::json::parse(data, [](int depth, auto, auto &) {
            if (depth > 6)
                throw std::runtime_error("Unexpected nesting");
            return true;
        });
        json.at("entries").get_to(next.entries);
        json.at("values").get_to(next.values);
        next = convert(next, unescape);
        auto valid = [](const std::string &path) {
            return path.starts_with('/') && !path.contains('\0');
        };
        for (auto &p : next.entries)
            if (!p.empty() && !valid(p))
                throw std::runtime_error("Invalid skin path");
        for (auto &[p, v] : next.values)
            if (!valid(p))
                throw std::runtime_error("Invalid skin path");
        if (encode(next) != data)
            throw std::runtime_error("Unknown skin settings");
    }
    profile = std::move(next);
    return data;
}

std::string Set::entry(int i) const {
    if (!profile.entries.at(i).empty())
        return profile.entries[i];
    if (!i)
        return paths[0];
    return fs::path(paths[2]) / launch::stages[i - 1];
}

std::unique_ptr<Selection> Set::load(int i, const fs::path &table,
                                     ResultScores scores, SelectionStart start,
                                     Header *draft) const {
    auto path = entry(i);
    try {
        if (!fs::path(path).is_absolute() || !fs::is_regular_file(path))
            throw std::runtime_error("Missing entry");
        if (!profile.entries[i].empty() && (i || path != paths[0])) {
            if (!fs::path(paths[2]).is_absolute())
                throw std::runtime_error("Missing skin root");
            auto rel =
                fs::canonical(path).lexically_relative(fs::canonical(paths[2]));
            if (rel.empty() || *rel.begin() == ".." ||
                fs::canonical(path) !=
                    fs::canonical(paths[2]) /
                        fs::path(path).lexically_relative(paths[2]))
                throw std::runtime_error("Outside skin root");
        }
        Header header;
        auto it = profile.values.find(path);
        start.values = it == profile.values.end() ? nullptr : &it->second;
        start.header = draft ? draft : &header;
        start.expectedType = types[i];
        auto result = std::make_unique<Selection>(path, table, scores, start);
        if (!start.deferFirstSample) {
            for (auto &item : result->items())
                if (item.id == "bg" && !item.path.empty() &&
                    !skin::Sheet(item.path).width)
                    throw std::runtime_error("Invalid skin background");
        }
        if (start.values)
            for (auto &[key, value] : *start.values)
                if (std::ranges::find(start.header->fields, key, &Field::key) ==
                    start.header->fields.end())
                    throw std::runtime_error("Unknown skin choice");
        return result;
    } catch (const std::exception &e) {
        if (draft)
            throw;
        std::fprintf(stderr, "%s skin: %s. Using launch defaults.\n", names[i],
                     e.what());
        Header fallback;
        start.header = &fallback;
        start.values = nullptr;
        start.expectedType = types[i];
        return std::make_unique<Selection>(Set{paths}.entry(i), table, scores,
                                           std::move(start));
    }
}

Editor::Editor(Set set, const fs::path &path)
    : draft(std::move(set)), file(path) {
    try {
        original = draft.read(file);
    } catch (...) {
        protection = "Move invalid skins.json aside and reopen to save.";
    }
    saved = draft.profile;
    for (auto &items : list)
        items.emplace_back();
    auto scan = [&](const fs::path &p) {
        try {
            if (!p.is_absolute() || !fs::is_regular_file(p))
                return;
            Header info;
            Selection inspect(p, {}, {}, {.header = &info, .inspect = true});
            auto type = std::ranges::find(types, info.type);
            if (type != types.end()) {
                auto i = type - types.begin();
                if (p != Set{draft.paths}.entry(i))
                    list[i].push_back(p.string());
            }
        } catch (...) {
            ++skipped;
        }
    };
    scan(draft.paths[0]);
    fs::path root = draft.paths[2];
    if (root.is_absolute() && root.lexically_normal() != root.root_path()) {
        try {
            for (auto &item : fs::recursive_directory_iterator(
                     root, fs::directory_options::skip_permission_denied)) {
                auto p = item.path();
                if (p != draft.paths[0] &&
                    (p.extension() == ".luaskin" || p.extension() == ".json") &&
                    fs::is_regular_file(item.symlink_status()))
                    scan(p);
            }
        } catch (...) {
            ++skipped;
        }
    }
    for (auto &items : list)
        std::ranges::sort(items);
    refresh();
}

void Editor::refresh() {
    error.clear();
    header = {};
    preview.reset();
    try {
        auto skin = draft.load(scene, {}, {.ex = 840, .bp = 7},
                               {.decorationSeed = 42}, &header);
        skin->sample(sample(phase));
        auto surface = std::shared_ptr<SDL_Surface>(
            SDL_CreateSurface(448, 252, SDL_PIXELFORMAT_XRGB8888),
            SDL_DestroySurface);
        if (!surface || !PreviewRenderer(*surface).present(*skin))
            throw std::runtime_error("Preview failed");
        preview = std::move(surface);
    } catch (const std::exception &e) {
        std::fprintf(stderr, "Skin preview: %s\n", e.what());
        error =
            "Preview failed. Change entry or press Delete to reset this scene.";
    }
    row = std::min(row, int(header.fields.size()) + 1);
}

void Editor::commit() {
    if (!protection.empty()) {
        error = protection;
        return;
    }
    for (int i = 0; i < 5; ++i) {
        auto path = draft.entry(i);
        auto &p = draft.profile;
        if (p.entries[i].empty() && !p.values.contains(path))
            continue;
        if (saved.entries[i] == p.entries[i] &&
            saved.values.contains(path) == p.values.contains(path) &&
            (!p.values.contains(path) ||
             saved.values.at(path) == p.values.at(path)))
            continue;
        try {
            Header check;
            auto skin = draft.load(i, i ? std::string{} : draft.paths[1], {},
                                   {}, &check);
            skin->sample(sample(0));
            skin->sample(sample(2));
        } catch (...) {
            error = std::string("Cannot apply ") + names[i] +
                    ". Check files or reset this scene.";
            return;
        }
    }
    try {
        writeProfile(file, original, draft.profile);
        applied = true;
    } catch (...) {
        error =
            "Cannot save skins.json. Check permissions or reopen after external edits.";
    }
}

bool Editor::press(SDL_Scancode key) {
    int step = key == SDL_SCANCODE_LEFT || key == SDL_SCANCODE_UP ? -1 : 1;
    switch (key) {
    case SDL_SCANCODE_ESCAPE:
        return true;
    case SDL_SCANCODE_RETURN:
        commit();
        return applied;
    case SDL_SCANCODE_UP:
    case SDL_SCANCODE_DOWN: {
        int n = 2 + header.fields.size();
        row = (row + n + step) % n;
        return false;
    }
    case SDL_SCANCODE_TAB:
        phase = (phase + 1) % 3;
        break;
    case SDL_SCANCODE_DELETE:
        draft.profile.values.erase(draft.entry(scene));
        draft.profile.entries[scene].clear();
        draft.profile.values.erase(draft.entry(scene));
        row = 1;
        break;
    case SDL_SCANCODE_LEFT:
    case SDL_SCANCODE_RIGHT:
        if (!row)
            scene = (scene + 5 + step) % 5;
        else if (row == 1)
            cycle(draft.profile.entries[scene], list[scene], step);
        else {
            auto &f = header.fields[row - 2];
            if (f.choices.empty() && !f.key.starts_with("offset:"))
                return false;
            f.change(step);
            draft.profile.values[draft.entry(scene)][f.key] = f.value;
        }
        break;
    default:
        return false;
    }
    refresh();
    return false;
}

void Editor::render(SDL_Surface *frame, TextRenderer &font) const {
    using namespace prism;
    skin::Target target{static_cast<uint32_t *>(frame->pixels),
                        960,
                        540,
                        frame->pitch / 4,
                        1,
                        1};
    auto rect = [&](SDL_Rect r, Color c) { SDL_FillSurfaceRect(frame, &r, c); };
    auto label = [&](const std::string &s, float x, float y, float w,
                     float size, Color c) {
        font.draw(s,
                  {.size = 32,
                   .overflow = 1,
                   .color = {Uint8(c >> 16), Uint8(c >> 8), Uint8(c), 255},
                   .box = {x, 540 - y, w, size},
                   .filter = true},
                  target);
    };
    label("Skin settings", 28, 50, 340, 28, text);
    label(saved == draft.profile ? "Saved" : "Unsaved changes", 508, 48, 260,
          16, focus);
    label(std::to_string(skipped) + " skipped", 795, 48, 130, 14, secondary);
    rect({24, 78, 454, 360}, panel);
    int count = header.fields.size() + 2;
    int first = std::max(0, row - 8);
    auto entry = fs::path(draft.entry(scene));
    auto shortPath = entry.lexically_relative(draft.paths[2]).string();
    if (shortPath.empty() || shortPath.starts_with(".."))
        shortPath = entry.filename();
    for (int i = first; i < std::min(first + 9, count); ++i) {
        auto y = 78 + 40 * (i - first);
        std::string key = i == 0   ? "Scene"
                          : i == 1 ? "Skin"
                                   : header.fields[i - 2].label;
        std::string value = i == 0 ? names[scene] : shortPath;
        if (i >= 2) {
            auto &f = header.fields[i - 2];
            value = f.labels.contains(f.value) ? f.labels.at(f.value) : f.value;
            key = display(key);
            if (f.key.starts_with("offset:")) {
                auto hint = key.find('(');
                if (hint != key.npos) {
                    if (i == row && error.empty() && protection.empty())
                        label(key.substr(hint), 28, 472, 904, 15, secondary);
                    key.resize(hint);
                }
            }
        }
        if (i == row)
            rect({24, y, 454, 40}, focus);
        label((i == row ? ">  " : "    ") + key, 32, y + 26, i == 1 ? 77 : 235,
              16, i == row ? onFocus : text);
        label(display(value), i == 1 ? 115 : 275, y + 26, i == 1 ? 350 : 190,
              15, i == row ? onFocus : secondary);
    }
    SDL_Rect box{508, 78, 448, 252};
    rect(box, panel);
    if (preview)
        SDL_BlitSurface(preview.get(), nullptr, frame, &box);
    label(std::string(names[scene]) + "   /   " +
              std::array{"Settled", "Opening", "Failed"}[phase],
          508, 364, 420, 17, text);
    label("Tab   Change sample      Delete   Reset scene", 508, 401, 430, 15,
          secondary);
    label(std::to_string(row + 1) + " / " + std::to_string(count), 508, 431,
          360, 14, secondary);
    label(error.empty() ? protection : error, 28, 472, 904, 16, warning);
    label(
        "Up / Down   Move         Left / Right   Change         Enter   Apply         Esc   Cancel",
        28, 514, 904, 16, text);
}
}
