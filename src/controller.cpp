#include "diagnostics.hpp"
#include "settings.hpp"
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>
#include <format>

namespace settings {
void Device::opened(Uint64 nowNs) {
    // A backend may publish initial button state after open returns.
    readyAt = nowNs + SDL_MS_TO_NS(100);
}

void Devices::add(SDL_JoystickID id, std::string guid, std::string name) {
    if (connected.contains(id)) {
        return;
    }

    for (auto &[_, device] : connected) {
        if (device.guid == guid) {
            ambiguous.insert(guid);
        }
    }
    bool reconnect = disconnected.erase(guid);
    connected.emplace(id, Device{std::move(guid), std::move(name)});
    if (reconnect) {
        connected.at(id).awaitingRelease.set();
    }
}

void Devices::remove(SDL_JoystickID id) {
    if (auto node = connected.extract(id)) {
        disconnected.insert(node.mapped().guid);
    }
}

SDL_JoystickID Devices::resolve(const std::string &guid, SDL_JoystickID choice) const {
    for (auto &[id, device] : connected) {
        if (device.guid == guid && (!ambiguous.contains(guid) || choice == id)) {
            return id;
        }
    }

    return 0;
}

SDL_JoystickID Editor::current() const {
    return draft ? devices.resolve(draft->pad.guid, pending)
                 : devices.resolve(active.pad.guid, chosen);
}

bool Editor::acceptsAxis(const SDL_JoyAxisEvent &a, bool focused) const {
    const auto &o = draft ? *draft : active;
    if (!focused || !a.which || a.axis + 1 != o.calibration().axis || a.which != current()) {
        return false;
    }

    const auto &device = devices.connected.at(a.which);
    // Ignore synthetic recentering queued immediately before removal.
    return a.timestamp >= device.readyAt &&
           (!device.handle || SDL_JoystickConnected(device.handle.get()));
}

void Editor::cycle() {
    preview = {};
    auto id = current();
    auto next = id ? devices.connected.upper_bound(id) : devices.connected.begin();
    auto &pad = draft->pad;
    if (!pad.guid.empty()) {
        cache[pad.guid] = pad;
    }
    pending = 0;
    pad = {};
    if (next != devices.connected.end()) {
        pending = next->first;
        pad = cache[next->second.guid];
        pad.guid = next->second.guid;
    }
}

std::string Editor::deviceName() const {
    if (auto id = current()) {
        return std::format("#{}  {}", id, devices.connected.at(id).name);
    }

    if (values().pad.guid.empty()) {
        return "Off";
    }

    return devices.ambiguous.contains(values().pad.guid) ? "Choose a device with Tab"
                                                         : "Saved device disconnected";
}

std::string Editor::monitor() const {
    if (auto id = current()) {
        auto &d = devices.connected.at(id);
        return d.button + "    " + d.axis;
    }

    return {};
}

bool Editor::offerSetup() const {
    if (!firstRun || !active.pad.guid.empty() || devices.connected.size() != 1) {
        return false;
    }

    const auto &guid = devices.connected.begin()->second.guid;
    return !devices.ambiguous.contains(guid);
}

void Editor::preselect() {
    if (firstRun && !browsed && draft->pad.guid.empty() && devices.connected.size() == 1 &&
        !devices.ambiguous.contains(devices.connected.begin()->second.guid)) {
        cycle();
    }
}

std::string Editor::liveAction() const {
    if (!open() || !controller) {
        return {};
    }

    if (auto id = current()) {
        const auto &held = devices.connected.at(id).held;
        std::string result;
        for (auto group : categories(true)) {
            for (int action : group.items) {
                if (action >= Axis) {
                    continue;
                }

                int button = draft->pad.buttons[action];
                if (button && held[button - 1]) {
                    if (!result.empty()) {
                        result += " + ";
                    }
                    result += caption(action);
                }
            }
        }

        if (!result.empty()) {
            return result;
        }
    }

    return {};
}

int Editor::joystick(const SDL_Event &event, bool focused, bool selection) {
    auto before = current();
    switch (event.type) {
    case SDL_EVENT_JOYSTICK_ADDED: {
        diagnostics::record("info input joystick_added");
        auto id = event.jdevice.which;
        if (devices.connected.contains(id)) {
            return 0;
        }

        std::unique_ptr<SDL_Joystick, decltype(&SDL_CloseJoystick)> handle(SDL_OpenJoystick(id),
                                                                           SDL_CloseJoystick);
        if (!handle) {
            return 0;
        }

        char guid[33]{};
        SDL_GUIDToString(SDL_GetJoystickGUID(handle.get()), guid, sizeof guid);
        auto name = SDL_GetJoystickName(handle.get());
        std::string label;
        if (name) {
            for (int i = 0; i < 64 && *name; ++i) {
                char bytes[4];
                auto cp = SDL_StepUTF8(&name, nullptr);
                label.append(bytes, SDL_UCS4ToUTF8(cp, bytes));
            }
        }
        devices.add(id, guid, label.empty() ? "Joystick" : label);
        auto &device = devices.connected.at(id);
        device.handle = std::move(handle);
        device.opened(SDL_GetTicksNS());
        int count = SDL_GetNumJoystickButtons(device.handle.get());
        for (int i = 0; i < count && i < 256; i++) {
            device.held[i] = SDL_GetJoystickButton(device.handle.get(), i);
        }
        break;
    }

    case SDL_EVENT_JOYSTICK_REMOVED:
        diagnostics::record("info input joystick_removed");
        devices.remove(event.jdevice.which);
        break;
    case SDL_EVENT_JOYSTICK_AXIS_MOTION:
        if (learningTurn() && focused && before && event.jaxis.which == before &&
            event.jaxis.axis < learning.size()) {
            auto &device = devices.connected.at(before);
            auto &a = event.jaxis;
            if (a.timestamp >= device.readyAt &&
                (!device.handle || SDL_JoystickConnected(device.handle.get()))) {
                auto c = draft->calibration();
                auto &motion = learning[a.axis];
                if (int direction = motion.sample(c, a.value, a.timestamp / 1000)) {
                    c.axis = a.axis + 1;
                    draft->calibrations[draft->pad.guid] = c;
                    preview = {motion, direction};
                    finishBinding();
                    return 0;
                }
            }
        }

        if (open() && controller && acceptsAxis(event.jaxis, focused)) {
            auto us = event.jaxis.timestamp / 1000;
            preview.motion.expire(us);
            if (int direction =
                    preview.motion.sample(values().calibration(), event.jaxis.value, us)) {
                preview.lastDirection = direction;
            }
        }

        if (before && event.jaxis.which == before && open() && controller) {
            devices.connected.at(before).axis =
                std::format("Axis {}  {}", event.jaxis.axis, event.jaxis.value);
        }

        return 0;
    case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
    case SDL_EVENT_JOYSTICK_BUTTON_UP: {
        auto &b = event.jbutton;
        auto it = devices.connected.find(b.which);
        if (it == devices.connected.end()) {
            return 0;
        }

        auto &device = it->second;
        bool down = event.type == SDL_EVENT_JOYSTICK_BUTTON_DOWN;
        bool initial = b.timestamp < device.readyAt;
        if (before == b.which && open() && controller) {
            device.button = std::format("Button {}  {}{}", b.button, down ? "down" : "up",
                                        initial ? " (initial)" : "");
        }

        if (!down) {
            device.awaitingRelease.reset(b.button);
        }

        if (device.held[b.button] == down) {
            return 0;
        }

        device.held[b.button] = down;
        if (down && selection && !open() && focused && !initial &&
            !device.awaitingRelease[b.button] && offerSetup()) {
            press(SDL_SCANCODE_F2);
            press(SDL_SCANCODE_F3);
            guided = true;
            startCapture();
            return 0;
        }

        if (before != b.which ||
            (down && (!focused || initial || device.awaitingRelease[b.button]))) {
            return 0;
        }

        int number = b.button + 1;
        if (!open()) {
            return down ? number : -number;
        }

        if (controller && capture && down) {
            if (guided && draft->pad.buttons[Start] == number) {
                close();
                return 0;
            }

            if (guided && draft->pad.action(number) >= 0) {
                message = "Already assigned. Press a different button.";
                return 0;
            }

            draft->pad.buttons[selected()] = number;
            finishBinding();
        }

        return 0;
    }

    default:
        return 0;
    }

    if (controller && open()) {
        if (event.type == SDL_EVENT_JOYSTICK_ADDED && !before && firstRun) {
            preselect();
        }

        if (before != current()) {
            blur();
        }
    }

    return 0;
}
} // namespace settings
