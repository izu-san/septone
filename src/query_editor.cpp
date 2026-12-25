#include "chart_query.hpp"
#include "selection_window.hpp"
#include <algorithm>
#include <chrono>
#include <numeric>
#include <string_view>

namespace {
bool visibleField(const Selection &skin) {
    return std::ranges::contains(skin.items(), 30, &Element::action);
}

std::string editingText(std::string value) {
    // Keep the insertion point in the narrow skin field.
    const auto *start = value.c_str();
    const auto *tail = start + value.size();
    for (int i = 0; i < 24 && tail > start; ++i) {
        SDL_StepBackUTF8(start, &tail);
    }
    return std::string(tail) + "|";
}

void positionCandidates(SDL_Window *window, const Selection &skin) {
    int w, h;
    if (!SDL_GetWindowSize(window, &w, &h)) {
        return;
    }
    const auto r = presentation::fit(w, h, skin.width(), skin.height());
    auto it = std::ranges::find(skin.items(), 30, &Element::action);
    if (it == skin.items().end()) {
        return;
    }
    SDL_Rect area{r.x + int(it->x * r.w / skin.width()),
                  r.y + r.h - int((it->y + it->h) * r.h / skin.height()),
                  int(it->w * r.w / skin.width()), int(it->h * r.h / skin.height())};
    SDL_SetTextInputArea(window, &area, 0);
}

void cycleSort(ChartQuery &query, int direction) {
    auto &sort = query.fields[ChartQuery::Order];
    sort = sort == ChartQuery::Source ? (direction > 0 ? ChartQuery::Name : ChartQuery::Miss)
                                      : (sort + direction + 8) % 8;
}

void capture(Selection &skin) {
    auto &view = *skin.query;
    view.rows.clear();
    view.capture = true;
    skin.move(0);
    view.capture = false;
}

void display(Selection &skin, const ChartQuery &query, std::string text) {
    auto &view = *skin.query;
    view.text = std::move(text);
    view.sort = query.fields[ChartQuery::Order] % 8;
    skin.move(0);
    view.order.clear();
}
}

QueryEditor::~QueryEditor() {
    cancel.request_stop();
    if (window && !sorting) {
        SDL_StopTextInput(window);
    }
}

void QueryEditor::close(Selection &skin) {
    if (pending.valid()) {
        cancel.request_stop();
        discarded = true;
    }
    if (!sorting) {
        SDL_StopTextInput(window);
    }
    window = nullptr;
    skin.query->rows.clear();
    display(skin, applied, applied.text);
}

bool QueryEditor::begin(SDL_Window *target, Selection &skin, int direction) {
    if (active() || pending.valid() || skin.folderDepth() != 2) {
        return false;
    }
    clearAt = 0;
    if (skin.query && (!direction || SDL_GetTicks() >= skin.query->reuseUntil)) {
        skin.query->invalidate();
    }
    if (!skin.query) {
        skin.query = std::make_unique<QueryView>();
        applied = {};
    }
    capture(skin);
    if (skin.query->rows.empty()) {
        return false;
    }

    window = target;
    draft = applied;
    composition.clear();
    sorting = direction != 0;
    if (sorting) {
        cycleSort(draft, direction);
        submit(skin);
    } else {
        display(skin, draft, editingText(draft.text));
        if (!visibleField(skin) || !SDL_StartTextInput(window)) {
            close(skin);
            return false;
        }
        positionCandidates(window, skin);
    }
    return true;
}

void QueryEditor::publish(Selection &skin, std::vector<int> indices) {
    applied = draft;
    skin.query->order = std::move(indices);
    close(skin);
}

void QueryEditor::submit(Selection &skin) {
    if (skin.query->rows.empty()) {
        capture(skin);
    }
    cancel = std::stop_source{};
    discarded = false;
    try {
        pending =
            std::async(std::launch::async,
                       [query = ChartQuery::parse(draft.text, draft.fields[ChartQuery::Order]),
                        rows = std::move(skin.query->rows), stop = cancel.get_token(),
                        reuse = std::move(skin.query->cache), remember = sorting]() mutable {
                           return query.run(rows, stop, {}, std::move(reuse), remember);
                       });
        display(skin, draft, "Searching...");
    } catch (const std::system_error &) {
        status(skin, "Cannot start search");
    }
}

void QueryEditor::poll(Selection &skin) {
    if (clearAt && SDL_GetTicks() >= clearAt) {
        clearAt = 0;
        if (skin.query) {
            display(skin, applied, applied.text);
        }
    }
    if (!pending.valid() ||
        pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        return;
    }
    ChartQuery::Result result;
    try {
        result = pending.get();
    } catch (const std::runtime_error &) {
        if (!discarded) {
            status(skin, "History unavailable");
        }
        return;
    } catch (const std::exception &) {
        if (!discarded) {
            status(skin, "Search failed");
        }
        return;
    }
    if (discarded) {
        return;
    }
    if (result.indices.empty()) {
        status(skin, result.unknown ? "No matches (" + std::to_string(result.unknown) + " unknown)"
                                    : "No matches");
        return;
    }
    if (!result.records.empty()) {
        if (!skin.query->reuseUntil) {
            skin.query->reuseUntil = SDL_GetTicks() + 15000;
        }
        skin.query->cache = std::move(result.records);
    }
    publish(skin, std::move(result.indices));
}

void QueryEditor::status(Selection &skin, std::string message) {
    if (sorting) {
        close(skin);
        display(skin, applied, message);
        clearAt = SDL_GetTicks() + 2000;
        if (!visibleField(skin)) {
            SDL_Log("%s", message.c_str());
        }
    } else {
        display(skin, draft, std::move(message));
    }
}

void QueryEditor::checkVisible(Selection &skin) {
    if (active() && !sorting && !visibleField(skin)) {
        close(skin);
    }
}

void QueryEditor::input(const SDL_Event &event, Selection &skin) {
    if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        close(skin);
        return;
    }
    const auto key = event.type == SDL_EVENT_KEY_DOWN &&
                             (!event.key.repeat || event.key.scancode == SDL_SCANCODE_BACKSPACE)
                         ? event.key.scancode
                         : SDL_SCANCODE_UNKNOWN;
    if (key == SDL_SCANCODE_ESCAPE && composition.empty()) {
        close(skin);
        return;
    }
    if (pending.valid()) {
        return;
    }

    if (!composition.empty() && event.type == SDL_EVENT_KEY_DOWN) {
        return;
    }
    if (key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_KP_ENTER) {
        submit(skin);
        return;
    } else if (key == SDL_SCANCODE_DELETE) {
        draft = {};
        if (skin.query->rows.empty()) {
            capture(skin);
        }
        std::vector<int> order(skin.query->rows.size());
        std::iota(order.begin(), order.end(), 1);
        publish(skin, std::move(order));
        return;
    }
    if (event.type == SDL_EVENT_TEXT_INPUT &&
        draft.text.size() + std::string_view(event.text.text).size() > 128) {
        composition.clear();
        status(skin, "Text too long");
        return;
    }
    if (edit(event, key)) {
        display(skin, draft, editingText(draft.text + composition));
    }
}

bool QueryEditor::edit(const SDL_Event &event, SDL_Scancode key) {
    if (event.type == SDL_EVENT_TEXT_EDITING) {
        if (composition.empty() && !*event.edit.text) {
            return false;
        }
        composition = event.edit.text;
    } else if (event.type == SDL_EVENT_TEXT_INPUT) {
        composition.clear();
        draft.text += event.text.text;
    } else if (key == SDL_SCANCODE_BACKSPACE && !draft.text.empty()) {
        auto i = draft.text.size() - 1;
        while (i > 0 && (draft.text[i] & 0xc0) == 0x80) {
            --i;
        }
        draft.text.resize(i);
    } else if (key == SDL_SCANCODE_LEFT || key == SDL_SCANCODE_RIGHT) {
        cycleSort(draft, key == SDL_SCANCODE_LEFT ? -1 : 1);
    } else {
        return false;
    }
    return true;
}

Route SelectionWindow::queryInput(const SDL_Event &event, bool joystick) {
    if (!search.active()) {
        return Route::Pass;
    }
    if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST && !controls.focus.active) {
        search.input(event, *skin);
        return Route::Pass;
    }
    if (joystick) {
        editor.joystick(event, false, false);
        if (event.type == SDL_EVENT_JOYSTICK_AXIS_MOTION && editor.acceptsAxis(event.jaxis, true)) {
            controls.settling = true;
            controls.wheel.direction = 1;
            controls.wheel.deadline =
                event.jaxis.timestamp / 1000 + editor.active.calibration().stopMs * 1000;
        }
        return Route::Handled;
    }
    if (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_TEXT_EDITING ||
        event.type == SDL_EVENT_TEXT_INPUT) {
        const auto id = event.type == SDL_EVENT_KEY_DOWN       ? event.key.windowID
                        : event.type == SDL_EVENT_TEXT_EDITING ? event.edit.windowID
                                                               : event.text.windowID;
        if (controls.focus.accepts(event, controls.returnedAt) &&
            (!id || id == controls.focus.window)) {
            search.input(event, *skin);
            return redraw("Chart search");
        }
        return Route::Handled;
    }
    if (event.type == SDL_EVENT_KEY_UP ||
        (event.type >= SDL_EVENT_MOUSE_MOTION && event.type <= SDL_EVENT_MOUSE_WHEEL)) {
        return Route::Handled;
    }
    return Route::Pass;
}
