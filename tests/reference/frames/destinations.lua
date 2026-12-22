-- Offline only. Reuse the sandbox and configuration pass, then branch
-- BEFORE the client's destination whitelist, layout and interpolation.
local root,entry,snapshot = ...
local function resolve(name)
    name = name:gsub("^skin/[^/]+/", "")
    if name:find("..",1,true) or name:sub(1,1)=="/" then return end
    return root.."/"..name
end
local source = assert(io.open("src/preview.lua")):read("a")
local source, count = source:gsub("local data=read%(0%)", "local data=read(0)\n    do return data end")
assert(count==1,"Decide parser changed")
source = source:sub(1,assert(source:find("local channels =",1,true))-1)
source = source .. [=[
return function(f)
    settings(f)
    if f.nav=="open" then descend(); timers[11]=clock
    elseif f.nav=="back" then songs,current=table.unpack(table.remove(parents)); timers[11]=clock end
    if f.step~=0 then
        current=(current-1+f.step)%#songs+1
        timers[11]=clock
    end
    if panel~=f.panel then
        if panel>0 then timers[20+panel],timers[30+panel]=nil,clock end
        panel=f.panel
        if panel>0 then timers[20+panel],timers[30+panel]=clock,nil end
    end
    flags[90],flags[91]=f.clear,not f.clear
    if result then refs[177]=f.bp end
    if playing then
        local height=skin.note.dst[1].h
        shifts[3],shifts[4]=offset(nil),offset(nil)
        shifts[4].y=-height*f.cover
    end
    refs[101],refs[104],refs[74],refs[107]=f.ex,f.combo,8,math.floor(f.level)
    if clock>(header.input or 0)*1000 then timers[1]=timers[1] or (deciding and clock or (header.input or 0)*1000) end
    timers[2],timers[40],timers[41]=f.fade,f.ready,f.play
    if result then timers[150],timers[151],timers[152]=0,0,0 end
    tick()
    for _,d in ipairs(skin.destination) do
        local selector=selectors[d.id]
        local image=selector and selector.images[1+(indices[selector.ref] or 0)] or d.id
        local src=images[image] or {}
        local start=0
        if type(d.timer)=="function" then start=invoke(d.timer)
        elseif d.timer and d.timer~=0 then start=timer(d.timer) end
        local visible=math.type(start)=="integer" and start~=off and d.dst and #d.dst>0
        if type(d.op)=="table" then
            for _,id in ipairs(d.op) do
                if type(id)~="number" or (id~=0 and option(math.abs(id))~=(id>0)) then visible=false end
            end
        elseif d.op then visible=false end
        if visible and d.draw then visible=invoke(d.draw) end
        if visible then
            local value=values[d.id] or texts[d.id]
            local label=""
            if value and value.ref then
                label=texts[d.id] and ((value.ref==10 or value.ref==12) and songs[current] or "")
                    or tostring(number(value.ref))
            end
            local function cell(n,div) return (n and n>0) and n/math.max(1,div or 1) or -1 end
            local fields={f.name,tostring(d.id),sources[src.src] or "",label,
                src.x or 0,src.y or 0,cell(src.w,src.divx),cell(src.h,src.divy),
                clock//1000-start//1000,d.loop or 0}
            local key={time=0,x=0,y=0,w=0,h=0,acc=0,a=255,r=255,g=255,b=255}
            for _,dst in ipairs(d.dst) do
                for k,v in pairs(dst) do key[k]=v end
                for _,k in ipairs({"time","x","y","w","h","acc","a","r","g","b"}) do
                    fields[#fields+1]=key[k]
                end
            end
            print(table.concat(fields,"\t"))
        end
    end
end
]=]
local sample = assert(load(source))(entry,resolve,nil,snapshot,nil,8,1,-1,-1)
local function start(ms) if ms>=0 then return ms*1000 end end
for row in io.lines() do
    local name,ms,step,panel,fade,ready,play,clear,ex,combo,level,graph,adjust,cover,bp,nav =
        row:match("^(%S+) (%d+) (%S+) (%d+) (%S+) (%S+) (%S+) (%d+) (%S+) (%d+) (%S+) (%d+) (%d+) (%d+) (%d+) (%a+)$")
    sample{name=name,us=ms*1000,step=tonumber(step),panel=adjust=="1" and 1 or tonumber(panel),
        adjust=adjust=="1",cover=cover/1000,bp=tonumber(bp),nav=nav,
        fade=start(tonumber(fade)),ready=start(tonumber(ready)),play=start(tonumber(play)),
        clear=clear=="1",ex=tonumber(ex),combo=tonumber(combo),level=tonumber(level),
        gaugeType=tonumber(graph),mode=2,gauge=2,fix=3,shift=0,sudden=true,bga=true,
        plays=0,clears=0,lamp=0,best=-1,minimum=-1,assist=0,offset=0,speed=100,duration=500}
end
