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
  if (connected.contains(id))
    return;
  for (auto &[_, device] : connected)
    if (device.guid == guid)
      ambiguous.insert(guid);
  bool reconnect = disconnected.erase(guid);
  connected.emplace(id, Device{std::move(guid), std::move(name)});
  if (reconnect)
    connected.at(id).awaitingRelease.set();
}
void Devices::remove(SDL_JoystickID id) {
  if (auto node = connected.extract(id))
    disconnected.insert(node.mapped().guid);
}
SDL_JoystickID Devices::resolve(const std::string &guid,
                                SDL_JoystickID choice) const {
  for (auto &[id, device] : connected)
    if (device.guid == guid && (!ambiguous.contains(guid) || choice == id))
      return id;
  return 0;
}
SDL_JoystickID Editor::current() const {
  return draft ? devices.resolve(draft->pad.guid, pending)
               : devices.resolve(active.pad.guid, chosen);
}
bool Editor::acceptsAxis(const SDL_JoyAxisEvent &a, bool focused) const {
  const auto &o = draft ? *draft : active;
  if (!focused || !a.which || a.axis + 1 != o.calibration().axis ||
      a.which != current())
    return false;
  const auto &device = devices.connected.at(a.which);
  // Ignore synthetic recentering queued immediately before removal.
  return a.timestamp >= device.readyAt &&
         (!device.handle || SDL_JoystickConnected(device.handle.get()));
}
void Editor::cycle() {
  preview = {};
  auto id = current();
  auto next =
      id ? devices.connected.upper_bound(id) : devices.connected.begin();
  auto &pad = draft->pad;
  if (!pad.guid.empty())
    cache[pad.guid] = pad;
  pending = 0;
  pad = {};
  if (next != devices.connected.end()) {
    pending = next->first;
    pad = cache[next->second.guid];
    pad.guid = next->second.guid;
  }
}
std::string Editor::deviceName() const {
  if (auto id = current())
    return std::format("#{}  {}", id, devices.connected.at(id).name);
  if (values().pad.guid.empty())
    return "Off";
  return devices.ambiguous.contains(values().pad.guid)
             ? "Choose a device with Tab"
             : "Saved device disconnected";
}
std::string Editor::monitor() const {
  if (auto id = current()) {
    auto &d = devices.connected.at(id);
    return d.button + "    " + d.axis;
  }
  return {};
}
bool Editor::padNavigation() const {
  auto id = current();
  return id && id == devices.resolve(active.pad.guid, chosen) &&
         active.pad.buttons[Settings];
}
SDL_Scancode Editor::selectionKey(const SDL_Event &event, bool focused) {
  int edge = joystick(event, focused);
  int action = edge > 0 ? active.pad.action(edge, SelectionContext) : -1;
  if (action < 0)
    return SDL_SCANCODE_UNKNOWN;
  if (!open()) {
    if (action != Settings)
      return active.keys[action];
    press(SDL_SCANCODE_F2);
    press(SDL_SCANCODE_LEFT);
    return SDL_SCANCODE_UNKNOWN;
  }
  switch (action) {
  case Up:
    return SDL_SCANCODE_UP;
  case Down:
    return SDL_SCANCODE_DOWN;
  case Parent:
    return SDL_SCANCODE_ESCAPE;
  case Settings:
    return SDL_SCANCODE_F3;
  case Open:
    if (controller || selected() >= Volume)
      return SDL_SCANCODE_RETURN;
    break;
  case History:
    for (int item :
         {int(Up), int(Down), int(Open), int(Parent), int(History), Settings})
      if (!draft->pad.buttons[item]) {
        message = "Bind all selection buttons before applying.";
        return SDL_SCANCODE_UNKNOWN;
      }
    return SDL_SCANCODE_F10;
  }
  return SDL_SCANCODE_UNKNOWN;
}
int Editor::joystick(const SDL_Event &event, bool focused) {
  auto before = current();
  switch (event.type) {
  case SDL_EVENT_JOYSTICK_ADDED: {
    auto id = event.jdevice.which;
    if (devices.connected.contains(id))
      return 0;
    std::unique_ptr<SDL_Joystick, decltype(&SDL_CloseJoystick)> handle(
        SDL_OpenJoystick(id), SDL_CloseJoystick);
    if (!handle)
      return 0;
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
    for (int i = 0; i < count && i < 256; i++)
      device.held[i] = SDL_GetJoystickButton(device.handle.get(), i);
    break;
  }
  case SDL_EVENT_JOYSTICK_REMOVED:
    devices.remove(event.jdevice.which);
    break;
  case SDL_EVENT_JOYSTICK_AXIS_MOTION:
    if (open() && controller && acceptsAxis(event.jaxis, focused)) {
      auto us = event.jaxis.timestamp / 1000;
      preview.motion.expire(us);
      if (int direction = preview.motion.sample(values().calibration(),
                                                event.jaxis.value, us))
        preview.lastDirection = direction;
    }
    if (before && event.jaxis.which == before && open() && controller)
      devices.connected.at(before).axis =
          std::format("Axis {}  {}", event.jaxis.axis, event.jaxis.value);
    return 0;
  case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
  case SDL_EVENT_JOYSTICK_BUTTON_UP: {
    auto &b = event.jbutton;
    auto it = devices.connected.find(b.which);
    if (it == devices.connected.end())
      return 0;
    auto &device = it->second;
    bool down = event.type == SDL_EVENT_JOYSTICK_BUTTON_DOWN;
    bool initial = b.timestamp < device.readyAt;
    if (before == b.which && open() && controller)
      device.button =
          std::format("Button {}  {}{}", b.button, down ? "down" : "up",
                      initial ? " (initial)" : "");
    if (!down)
      device.awaitingRelease.reset(b.button);
    if (device.held[b.button] == down)
      return 0;
    device.held[b.button] = down;
    if (before != b.which ||
        (down && (!focused || initial || device.awaitingRelease[b.button])))
      return 0;
    int number = b.button + 1;
    if (!open())
      return down ? number : -number;
    if (!capture && down && padNavigation())
      return number;
    if (controller && capture && down) {
      draft->pad.buttons[selected()] = number;
      capture = false;
    }
    return 0;
  }
  default:
    return 0;
  }
  if (before != current() && controller && open())
    blur();
  return 0;
}
} // namespace settings
