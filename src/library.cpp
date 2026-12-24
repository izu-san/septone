#include "library.hpp"
#include <algorithm>
#include <nlohmann/json.hpp>

namespace launch {
using Json = nlohmann::json;

Library::Library(const std::filesystem::path &snapshot) {
    if (!snapshot.is_absolute() || snapshot.filename() != "tables.tsv") {
        status = "Choose an absolute tables.tsv path in a private directory.";
        warning = true;
        return;
    }

    directory = snapshot.parent_path();
    start("list");
}

Library::~Library() {
    stop();
}

void Library::stop() {
    if (process) {
        SDL_KillProcess(process, true);
        SDL_WaitProcess(process, true, nullptr);
        SDL_DestroyProcess(process);
        process = nullptr;
    }
}

void Library::start(const std::string &request) {
    const char *args[]{"python3",       "-I",   "-u", TABLE_SCRIPT, "--client", directory.c_str(),
                       request.c_str(), nullptr};
    process = SDL_CreateProcess(args, true);
    timer = {SDL_GetTicks()};
    buffer.clear();
    result.clear();
    warning = !process;
    status = process ? "Reading library..."
                     : "Cannot start Python 3.11+. Check installation and draft size.";
}

void Library::poll() {
    if (!process) {
        return;
    }

    bool progress = false;
    int code = 0;
    bool done = SDL_WaitProcess(process, false, &code);
    char chunk[4096];
    while (auto n = SDL_ReadIO(SDL_GetProcessOutput(process), chunk, sizeof chunk)) {
        progress = true;
        buffer.append(chunk, n);
        while (auto end = buffer.find('\n') + 1) {
            auto line = buffer.substr(0, end - 1);
            if (line.starts_with("[[")) {
                result = std::move(line);
            } else {
                status = std::move(line);
            }
            buffer.erase(0, end);
        }
    }

    if (!done) {
        if (timer.expired(SDL_GetTicks(), progress)) {
            stop();
            ready = false;
            warning = true;
            status = "Timed out. Reopen the library to check saved changes.";
            return;
        }

        return;
    }

    SDL_DestroyProcess(process);
    process = nullptr;
    warning = code != 0;
    if (warning) {
        if (!status.starts_with("Library error:")) {
            status = "Job failed. Check Python and library files.";
        }

        return;
    }

    try {
        auto data = Json::parse(result);
        data.at(0).get_to(roots);
        data.at(1).get_to(tables);
        data.at(2).get_to(revision);
        if (!ready) {
            status = "Ready";
        }
        ready = true;
        dirty = false;
        row = std::clamp(row, 0, std::max(0, int(roots.size() + tables.size()) - 1));
        warning = status.contains("unavailable");
    } catch (const Json::exception &) {
        ready = false;
        warning = true;
        status = "Cannot read registrations. Check library.json.";
    }
}

bool Library::handle(const SDL_Event &e) {
    if (process) {
        return false;
    }

    auto append = [&](const std::string &s) {
        if (input.size() + s.size() <= 4095 && s.find_first_of("\r\n\t") == std::string::npos) {
            input += s;
        } else {
            status = "Use a single line up to 4095 bytes.";
            warning = true;
        }
    };
    if (editing && e.type == SDL_EVENT_TEXT_INPUT) {
        append(e.text.text);
    }

    if (e.type != SDL_EVENT_KEY_DOWN) {
        return false;
    }

    auto key = e.key.scancode;
    if (e.key.repeat && key != SDL_SCANCODE_BACKSPACE) {
        return false;
    }

    if (!ready) {
        return key == SDL_SCANCODE_ESCAPE;
    }

    if (editing) {
        if (key == SDL_SCANCODE_ESCAPE) {
            editing = SDL_SCANCODE_UNKNOWN;
        }

        if (key == SDL_SCANCODE_V && (e.key.mod & SDL_KMOD_CTRL)) {
            auto paste = SDL_GetClipboardText();
            if (paste) {
                append(paste);
            }
            SDL_free(paste);
        }

        if (key == SDL_SCANCODE_BACKSPACE && !input.empty()) {
            auto end = input.c_str() + input.size();
            SDL_StepBackUTF8(input.c_str(), &end);
            input.resize(end - input.c_str());
        }

        if (key == SDL_SCANCODE_RETURN) {
            bool folder = editing == SDL_SCANCODE_F1;
            bool duplicate = folder ? std::ranges::find(roots, input) != roots.end()
                                    : std::ranges::any_of(tables, [&](auto &entry) {
                                          return entry.second == input;
                                      });
            if (!(folder ? input.starts_with("/") : input.starts_with("https://")) || duplicate) {
                warning = true;
                status = "Use a new absolute folder or HTTPS header JSON URL.";
                return false;
            }

            if (folder) {
                roots.push_back(input);
            } else {
                tables.emplace_back("", input);
            }
            row = int(roots.size() + (folder ? 0 : tables.size())) - 1;
            editing = SDL_SCANCODE_UNKNOWN;
            dirty = true;
            status.clear();
        }

        return false;
    }

    int count = int(roots.size() + tables.size());
    int index = row - int(roots.size());
    switch (key) {
    case SDL_SCANCODE_ESCAPE:
        return true;
    case SDL_SCANCODE_F1:
    case SDL_SCANCODE_F2:
        editing = key;
        input.clear();
        break;
    case SDL_SCANCODE_UP:
        if (count) {
            row = (row + count - 1) % count;
        }
        break;
    case SDL_SCANCODE_DOWN:
        if (count) {
            row = (row + 1) % count;
        }
        break;
    case SDL_SCANCODE_LEFT:
    case SDL_SCANCODE_RIGHT: {
        int step = key == SDL_SCANCODE_LEFT ? -1 : 1;
        if (index >= 0 && index + step >= 0 && index + step < int(tables.size())) {
            std::swap(tables[index], tables[index + step]);
            row += step;
            dirty = true;
        }
        break;
    }

    case SDL_SCANCODE_DELETE:
        if (count) {
            if (index < 0) {
                roots.erase(roots.begin() + row);
            } else {
                tables.erase(tables.begin() + index);
            }
            row = std::max(0, std::min(row, count - 2));
            dirty = true;
        }
        break;
    case SDL_SCANCODE_F5:
    case SDL_SCANCODE_F10:
        start(Json::array({roots, tables, key == SDL_SCANCODE_F5, revision}).dump());
        break;
    default:
        break;
    }

    return false;
}
}
