-- In a disposable copy, replace data/scripts/init.lua with this file,
-- copy the map to data/maps/bridges.map and run tank.exe --minimized.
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
local function breakBrick(x,y)
    for _,o in ipairs(objects_of_type("wall_brick")) do
        local a,b = tile(o)
        if a==x and b==y then damage(500,o) return end
    end
    error("missing brick")
end

local function test()
    loadmap("maps/bridges.map")
    assert(exists("four_bridges") and count("respawn_point")==8)
    for _,kind in ipairs({"weap_minigun","weap_autocannon"}) do
        local blue,red = 0,0
        for _,w in ipairs(objects_of_type(kind)) do
            local x,y = tile(w)
            if x<18 and y<18 then blue=blue+1 end
            if x>86 and y>86 then red=red+1 end
        end
        assert(blue==2 and red==2)
    end
    local occupied = {}
    local caches,blocks,doors = 0,0,0
    for _,kind in ipairs({"water","wall_concrete","wall_brick","crate"}) do
        for _,o in ipairs(objects_of_type(kind)) do
            local x,y = tile(o)
            assert(x>=0 and x<105 and y>=0 and y<105)
            local key = y*105+x
            assert(not occupied[key],"overlap at "..x..","..y)
            occupied[key] = true
            if kind=="wall_brick" or kind=="crate" then
                if o.on_destroy:find("bridges.open") then doors=doors+1
                else
                    blocks=blocks+1
                    if o.on_destroy:find("bridges.item") then caches=caches+1 end
                end
            end
        end
    end
    assert(doors==84 and caches==20 and blocks==20*16)
    breakBrick(51,47)
    assert(count("weap_gauss")==0)
    save("bridges.sav")
    load("bridges.sav")
    breakBrick(52,47)
    assert(count("weap_gauss")==1)
    assert(count("pu_health")==0)
    for _,kind in ipairs({"wall_brick","crate"}) do
        for _,o in ipairs(objects_of_type(kind)) do damage(500,o) end
    end
    assert(count("weap_gauss")==1 and count("pu_health")>=4 and count("pu_booster")>=8)
    local total,loot = 0,{}
    for _,kind in ipairs({"pu_health","pu_booster","weap_rockets","weap_cannon",
            "weap_plazma","weap_ripper","weap_zippo","weap_bfg"}) do
        for _,o in ipairs(objects_of_type(kind)) do
            local x,y = tile(o)
            assert(not loot[y*105+x])
            loot[y*105+x] = kind
            total=total+1
        end
    end
    assert(total==20+20,"unexpected loot count "..total)
    for key,kind in pairs(loot) do
        assert(loot[105*105-1-key]==kind,"unbalanced reward at "..key)
    end
    for _,pair in ipairs({{7*105+39,22*105+45},{39*105+7,45*105+22}}) do
        local a,b = loot[pair[1]],loot[pair[2]]
        if a=="pu_booster" then a,b=b,a end
        assert(a:find("^weap_") and b=="pu_booster")
    end
    local tank = actor("tank",400,400,{})
    equip(tank,objects_of_type("weap_minigun")[1])
    equip(tank,objects_of_type("weap_gauss")[1])
    assert(count("weap_minigun")==3)
    kill(tank)
    assert(count("weap_gauss")==0)
    print("FOUR_BRIDGES_OK")
end
local ok,why = pcall(test)
if not ok then print("FOUR_BRIDGES_FAILED",why) end
pushcmd(function() quit() end,0.2)
