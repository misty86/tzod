-- Run in a disposable copy as data/scripts/init.lua with maps/bridges.map.
package.path = "data/scripts/?.lua"
require "autocomplete"
require "func"
require "vehicles"
require "weapons"
require "names"

local function count(kind) return #objects_of_type(kind) end
local function tile(o)
    local x,y = position(o)
    return (x-16)/32,(y-16)/32
end
local function key(x,y) return y*170+x end
local bonuses = {"pu_health","pu_booster","pu_shield","pu_shock"}
local function bonusCount()
    local n = 0
    for _,kind in ipairs(bonuses) do n = n+count(kind) end
    return n
end
local function test()
    loadmap("maps/bridges.map")
    assert(exists("four_bridges") and count("respawn_point")==16)
    local teams = {0,0}
    for _,spawn in ipairs(objects_of_type("respawn_point")) do
        local x,y = tile(spawn)
        assert((spawn.team==1 and x<32 and y<32) or (spawn.team==2 and x>137 and y>137))
        teams[spawn.team] = teams[spawn.team]+1
    end
    assert(teams[1]==8 and teams[2]==8)
    for _,kind in ipairs({"weap_minigun","weap_autocannon"}) do
        local blue,red = 0,0
        for _,w in ipairs(objects_of_type(kind)) do
            local x,y = tile(w)
            if x<32 and y<32 then blue=blue+1 end
            if x>137 and y>137 then red=red+1 end
        end
        assert(blue==4 and red==4)
    end
    local occupied,caches = {},{}
    for _,kind in ipairs({"water","wall_concrete","wall_brick","wood","user_sprite"}) do
        for _,o in ipairs(objects_of_type(kind)) do
            local x,y = tile(o)
            assert(x>=0 and x<170 and y>=0 and y<170)
            assert(not occupied[key(x,y)],"overlap at "..x..","..y)
            occupied[key(x,y)] = kind
            if kind=="wall_brick" then
                local id = tonumber(o.on_destroy:match("bridges.breakBrick%((%d+)%)"))
                if id then
                    caches[id] = caches[id] or {}
                    table.insert(caches[id],o)
                end
            end
        end
    end
    -- Cross both water channels between a short and a long bridge.
    for _,sum in ipairs({116,222}) do
        for offset=-52,52,2 do
            local kind = occupied[key((sum+offset)/2,(sum-offset)/2)]
            assert(kind=="water" or kind=="user_sprite")
        end
    end
    local loot = {}
    for _,kind in ipairs({"pu_health","pu_booster","pu_shield","pu_shock","weap_rockets",
                          "weap_cannon","weap_plazma","weap_ripper","weap_zippo","weap_bfg"}) do
        for _,o in ipairs(objects_of_type(kind)) do
            local x,y = tile(o)
            assert(not occupied[key(x,y)] and not loot[key(x,y)])
            loot[key(x,y)] = kind
        end
    end
    local total = 0
    for k,kind in pairs(loot) do
        assert(loot[170*170-1-k]==kind)
        total = total+1
    end
    assert(total==14 and bonusCount()==10 and count("weap_gauss")==1)
    local gx,gy = tile(objects_of_type("weap_gauss")[1])
    assert(gx==84.5 and gy==84.5)

    -- Leave one brick standing in each cache, then resume after a save.
    assert(#caches==10)
    local centers = {}
    for i,bricks in ipairs(caches) do
        assert(#bricks==4)
        local xmin,ymin,xmax,ymax = 170,170,0,0
        for j,o in ipairs(bricks) do
            local x,y = tile(o)
            xmin,ymin = math.min(xmin,x),math.min(ymin,y)
            xmax,ymax = math.max(xmax,x),math.max(ymax,y)
            if j<4 then damage(500,o) end
        end
        assert(xmax==xmin+1 and ymax==ymin+1)
        centers[key(xmin+0.5,ymin+0.5)] = true
    end
    assert(bonusCount()==10)
    save("bridges.sav")
    load("bridges.sav")
    for _,o in ipairs(objects_of_type("wall_brick")) do damage(500,o) end
    assert(bonusCount()==15)
    local finds = 0
    for _,kind in ipairs(bonuses) do
        for _,o in ipairs(objects_of_type(kind)) do
            local x,y = tile(o)
            if not loot[key(x,y)] then
                assert(centers[key(x,y)])
                centers[key(x,y)] = nil
                finds = finds+1
            end
        end
    end
    assert(finds==5)
    local tank = actor("tank",880,400,{})
    equip(tank,objects_of_type("weap_minigun")[1])
    equip(tank,objects_of_type("weap_gauss")[1])
    assert(count("weap_minigun")==7)
    kill(tank)
    assert(count("weap_gauss")==0)
    print("FOUR_BRIDGES_OK")
end
local ok,why = pcall(test)
if not ok then print("FOUR_BRIDGES_FAILED",why) end
pushcmd(function() quit() end,0.2)
