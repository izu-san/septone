-- Test-only prelude. The host records identifiers and field kinds privately.
local callbackNames, actions = {}, {}
local function trace(...)
    io.stderr:write("TRACE\t",entry)
    for i=1,select("#",...) do
        io.stderr:write("\t",tostring((select(i,...))))
    end
    io.stderr:write("\n")
end

local fields = {op=true, timer=true, ref=true, act=true, offset=true, offsets=true,
                blend=true, filter=true, overflow=true, angle=true, cycle=true,
                center=true, clip_w=true, len=true, event=true, align=true}
local function inspect(s)
    local types={}
    local function walk(t,path,field,depth)
        assert(depth<=32,"trace nesting limit")
        for k,v in pairs(t) do
            local index=type(k)=="number"
            local name=index and field or tostring(k)
            local child=index and path or path.."."..name
            if type(v)=="table" then
                walk(v,child,name,depth+1)
            elseif type(v)=="function" then
                callbackNames[v]=child
                trace("callback",child)
            elseif fields[name] and type(v)=="number" then
                trace("field",child,v)
            end
        end
    end
    for k,v in pairs(s) do
        if type(v)=="table" then
            trace("section",k,#v)
            walk(v,k,k,1)
            if k~="destination" and k~="source" and k~="font" then
                for _,t in ipairs(v) do
                    if type(t)=="table" and t.id then
                        types[t.id]=k
                        if t.act then actions[t.id]=true end
                    end
                end
                if v.id then types[v.id]=k end
            end
        end
    end
    for index,d in ipairs(s.destination or {}) do
        local rotated=false
        for _,frame in ipairs(d.dst or {}) do
            if frame.angle and frame.angle~=0 then rotated=true end
        end
        trace("destination",index,types[d.id] or "special",d.blend or 0,
              d.filter or 0,rotated,actions[d.id] or false)
    end
end
