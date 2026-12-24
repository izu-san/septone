"""Generate a separate diagnostic Lua host without touching production sources."""

from pathlib import Path
import sys


def instrument(modules):
    def before(anchor, code):
        if sum(source.count(anchor) for source in modules.values()) != 1:
            raise ValueError(f"Expected one host marker {anchor}")
        for name, source in modules.items():
            modules[name] = source.replace(anchor, code + "\n" + anchor)

    prelude = Path(__file__).with_suffix(".lua").read_text()
    before("host.current = 1", "local entry = host.entry\n" + prelude +
           "\nhost.trace, host.traceSkin, host.callbackNames = trace, inspect, callbackNames")
    for name in modules.keys() - {"navigation.lua"}:
        modules[name] = modules[name].replace("local host = ...",
            "local host = ...\nlocal trace, callbackNames = host.trace, host.callbackNames")
    before('    assert(peek()=="","trailing Decide data")', "    host.traceSkin(data)")
    before("local function index(entries", "if not host.deciding then host.traceSkin(skin) end")
    before("    local env = {", """
    for name,fn in pairs(state) do
        if type(fn)=="function" then
            state[name]=function(...)
                local id=select(1,...)
                local result=fn(...)
                local kind="native"
                if name=="number" then
                    if result==unset then kind="unset"
                    elseif refs[id]==nil then kind="unavailable" end
                elseif name=="text" and id~=10 and id~=12 then kind="unavailable"
                elseif name=="event_index" and host.indices[id]==nil then kind="unavailable"
                elseif name=="option" then
                    kind=host.chosen[id] and "configured" or
                        (flags[id]~=nil or id==1 or id==2 or id>=21 and id<=23)
                        and "native" or "unavailable"
                end
                trace("api",name,type(id)=="number" and id or "-",kind)
                return result
            end
        end
    end""")
    before("    local ok, value = pcall(fn,...)", '    trace("call",callbackNames[fn] or "host")')
    before("    host.clock=f.us", '    trace("sample",f.us,f.panel)')
    before("    local start = 0\n    if type(item.timer)", """
    trace("evaluate",item.key)
    if type(item.timer)=="number" then
        trace("timer",item.timer,timer(item.timer)==off and "off" or "on")
    end""")
    before('        if type(id)~="number" or (id~=0', '        trace("op",id)')
    before("    return r.angle,item.pivot", """
    trace("emit",item.key,item.blend,item.filter,r.angle,r.clip_w,item.path~=nil)""")
    before("    if not active[id] then", '    trace("write",id,start==off and "off" or "on")')
    before("    local event = events[id]", '    trace("event",type(id)=="number" and id or "callback")')
    before("                if direct[target.act]", '                trace("click",type(target.act)=="number" and target.act or "callback")')
    before("    local n=value.sample", '    trace("digits",value.ref, value.value and "callback" or refs[value.ref]~=nil and "native" or "unavailable")')
    before("        local n=type(set.value)", '        trace("imageset",set.ref,set.value and "callback" or host.indices[set.ref]~=nil and "native" or "unavailable")')
    before("    local target=selectors[item.key]", """
    if item.image and not item.path then
        local def=images[item.key]
        local src=def and sources[def.src]
        trace("unresolved",item.key,def and def.src,src)
    end
    if text and #text>0 then
        local label=relative or item.label or {}
        trace("text",item.key,label.font and label.font~="" and "resolved" or "fallback")
    end""")
    before("            host.timers[t.id]=math.type", '            trace("custom",t.id,value==off and "off" or "on")')
    before("    if flags[id]~=nil", '    trace("condition",id,(flags[id]~=nil or id==1 or id==2) and "native" or chosen[id] and "configured" or "unavailable")')


if __name__ == "__main__":
    root = Path(__file__).resolve().parents[3] / "src/preview"
    modules = {path.name: path.read_text() for path in root.glob("*.lua")}
    instrument(modules)
    output = Path(sys.argv[1])
    output.mkdir()
    for name, source in modules.items():
        with (output / name).open("x") as out:
            out.write(source)
