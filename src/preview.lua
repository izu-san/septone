-- Each VM owns one host. Only the sandbox creates environments for external code.
local host, modules = {}
modules, host.regular,
    host.entry, host.resolve, host.emit, host.snapshot,
    host.ex, host.bp, host.bestEx,
    host.bestBp, host.depthAtStart, host.barMovedUs, host.breaks,
    host.randomDecoration, host.bestCombo, host.scene, host.configure,
    host.inspect, host.catalogued, host.validateHeader = ...

host.readCourse, host.pollTitles = modules.course, modules.pollTitles

local function initialize(name)
    local source = assert(modules[name], "missing preview module " .. name)
    local chunk = assert(load(source, "@preview/" .. name .. ".lua", "t"))
    return chunk(host)
end

initialize("navigation")
initialize("sandbox")
initialize("configuration")
if host.inspect then return end

initialize("layout")
initialize("widgets")
if host.scene == 5 then return initialize("selection") end
return initialize("play")
