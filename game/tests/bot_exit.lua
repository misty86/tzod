-- Run as scripts/init.lua in a disposable copy with 4 Bridges installed
-- as maps/bridges.map. A bot starts facing the end of a narrow pocket.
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
local x,y=1536,1536
actor("respawn_point",x,y,{team=1,dir=0})
actor("wall_concrete",x+37,y,{})
for offset=0,96,32 do
    for _,side in ipairs({-1,1}) do
        actor("wall_concrete",x-offset,y+side*37,{})
    end
end
actor("weap_minigun",x-192,y,{})
service("ai",{team=1,vehname="driver",level=2,skin="blue"})
local escaped=false
for i=1,24 do
    pushcmd(function()
        if exists("driver") then
            local px,py=position("driver")
            if px<x-130 then escaped=true end
        end
    end,balance.player_respawn+i/4)
end
pushcmd(function()
    print(escaped and "BOT_EXIT_OK" or "BOT_EXIT_FAILED")
    quit()
end,balance.player_respawn+6.1)
