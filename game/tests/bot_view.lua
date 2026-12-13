-- Run in a disposable 640x480 copy as scripts/init.lua with 4 Bridges
-- installed as maps/bridges.map. Scripted targets exercise the firing check
-- even when the normal target selection is disabled.
package.path = "data/scripts/?.lua"
require "autocomplete"
require "func"
require "vehicles"
require "weapons"
require "names"

conf.sv_timelimit,conf.sv_fraglimit = 0,0
loadmap("maps/bridges.map")
for _,kind in ipairs({"respawn_point","water","wall_concrete","wall_brick","crate","weap_minigun","weap_autocannon"}) do
    for _,obj in ipairs(objects_of_type(kind)) do kill(obj) end
end
local cases = {
    {448,0,true}, {512,0,false}, {0,336,true}, {0,400,false}, {512,0,false,"weap_gauss"}
}
for i,c in ipairs(cases) do
    local x,y=400+(i-1)*576,800
    actor("respawn_point",x,y,{team=i,dir=c[1]==0 and math.pi/2 or 0})
    c.bot=service("ai",{team=i,vehname="bot"..i,level=4,active=0,skin="red"})
    c.target=actor("wall_brick",x+c[1],y+c[2],{name="target"..i})
    c.hp=c.target.health
end
local function check(time,callback)
    pushcmd(function()
        local ok,err=pcall(callback)
        if not ok then print("BOT_VIEW_FAILED",err) quit() end
    end,time)
end
check(balance.player_respawn+0.2,function()
    for i,c in ipairs(cases) do
        local v=object("bot"..i)
        local x,y=position(v)
        equip(v,actor(c[4] or "weap_cannon",x,y,{}))
        assert(ai_attack(c.bot,c.target))
    end
end)
check(balance.player_respawn+2,function()
    for i,c in ipairs(cases) do
        local hit=not exists("target"..i) or c.target.health<c.hp
        assert(hit==c[3],"case "..i.." hit="..tostring(hit))
    end
    print("BOT_VIEW_OK")
    quit()
end)
