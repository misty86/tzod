-- In a disposable copy of the game, replace data/scripts/init.lua with this
-- file and copy the Kopateli map to data/maps/diggers.map. Run tank.exe
-- --minimized and look for DIGGERS_OK in log.txt.
package.path = "data/scripts/?.lua"
require "autocomplete"
require "func"
require "vehicles"
require "weapons"
require "names"
conf.sv_timelimit, conf.sv_fraglimit, conf.sv_speed = 0, 0, 400

local function at(kind, x, y)
    for _, o in ipairs(objects_of_type(kind)) do
        local px, py = position(o)
        if px == x and py == y then return o end
    end
end

local function walls()
    local grid = {}
    for _, w in ipairs(objects_of_type("wall_brick")) do
        local x,y = position(w)
        grid[y*65536 + x] = w
    end
    return grid
end

local function block(grid, x, y)
    local k = y*65536 + x
    return {grid[k], grid[k+32], grid[k+32*65536], grid[k+32*65536+32]}
end

local function checkBlock(grid, p, count)
    local n = 0
    for _, brick in pairs(block(grid,p[1],p[2])) do n = n+1 end
    assert(n == count, "block at "..p[1]..","..p[2].." has "..n.." bricks")
end

-- equip bypasses the on_pickup script that the game runs after a collision.
local function takeRam(tank)
    local ram = assert(at("weap_ram",128,64))
    equip(tank,ram)
    assert(loadstring("return function(who) "..ram.on_pickup.." end"))()(tank)
    assert(not at("weap_ram",128,64))
end

local function nearSpawn(x,y,spawns)
    for _,spawn in ipairs(spawns) do
        local sx,sy=position(spawn)
        if math.abs(x-sx)<224 and math.abs(y-sy)<128 then return true end
    end
    return false
end

local sites = {}
local exit = {208,48}
local looseX,looseY
local function setup()
    loadmap("maps/diggers.map")
    assert(exists("diggers_spawn"))
    assert(#objects_of_type("weap_ram")==19)
    for _,ram in ipairs(objects_of_type("weap_ram")) do
        assert(ram.on_pickup~="")
    end
    local spawns=objects_of_type("respawn_point")
    local drops, med, booster = 0
    local grid = walls()
    local bricks = #objects_of_type("wall_brick")
    print("BRICKS",bricks)
    assert(bricks>7000)
    for _,kind in ipairs({"water","user_sprite","wood"}) do
        for _,o in ipairs(objects_of_type(kind)) do
            local x,y=position(o)
            assert(not grid[y*65536+x],kind.." covered by a brick")
        end
    end
    for _,w in pairs(grid) do
        local s = w.on_destroy
        if s:find("actor") then
            assert(s:find("single_use"))
            drops = drops+1
            if s:find("pu_health") then med=w end
            if s:find("pu_booster") then booster=w end
        end
    end
    print("CACHES", drops)
    assert(drops==124 and med and booster)
    local t=actor("tank",64,64,{name="carrier"})
    local function recover(w,kind)
        local x,y=position(w)
        if not kind then kind=w.on_destroy:match('actor%("([^"]+)"') end
        assert(not at(kind,x,y))
        damage(500,w)
        local o=assert(at(kind,x,y))
        equip(t,o)
        return o
    end
    damage(30,t)
    recover(med,"pu_health")
    assert(#objects_of_type("pu_health")==0)
    local first=recover(object("dig_start_1"))
    first.name="first"
    recover(booster,"pu_booster")
    local second=recover(object("dig_start_2"))
    second.name="second"
    assert(not exists("first") and #objects_of_type("pu_booster")==0)
    kill(t)
    assert(not exists("second"))
    print("ONE_SHOT_OK")
    local cache=object("dig_start_3")
    looseX,looseY=position(cache)
    local kind=cache.on_destroy:match('actor%("([^"]+)"')
    damage(500,cache)
    at(kind,looseX,looseY).name="forgotten"
    grid=walls()
    takeRam(actor("tank",3136,64,{name="ram_carrier"}))
    -- Clear a real 2x2 patch across the edge of the first start's exit.
    checkBlock(grid,exit,4)
    for _,w in ipairs(block(grid,exit[1],exit[2])) do damage(500,w) end
    assert(can_place_block(224,64,64,64))
    grid=walls()
    for y=48,3100,160 do
        for x=48,3100,160 do
            local bricks=block(grid,x,y)
            local free=not nearSpawn(x+16,y+16,spawns)
            for i=1,4 do
                if not bricks[i] or bricks[i].on_destroy:find("actor") then free=false end
            end
            if free and #sites<50 then
                for _,w in ipairs(bricks) do damage(500,w) end
                if can_place_block(x+16,y+16,64,64) then
                    sites[#sites+1]={x,y}
                end
            end
        end
    end
    print("SITES",#sites)
    assert(#sites==50)
    local a,b=sites[1],sites[2]
    actor("tank",a[1]+16,a[2]+16,{name="blocker"})
    single_use(actor("weap_cannon",a[1],a[2],{name="waiting"}))
    single_use(actor("pu_health",b[1],b[2],{name="untouched"}))
    for i=3,#sites do
        local p=sites[i]
        single_use(actor("weap_cannon",p[1],p[2],{name="loose"..i}))
    end
    single_use(actor("weap_minigun",sites[3][1]+32,sites[3][2]+32,{name="extra"}))
    assert(not can_place_block(a[1]+16,a[2]+16,64,64))
    assert(not can_place_block(b[1]+16,b[2]+16,64,64))
    assert(not can_place_block(a[1]+16+90,a[2]+16,64,64))
    save("regrowth.sav")
    load("regrowth.sav")
    assert(exists("diggers_spawn") and exists("blocker") and exists("untouched"))
    print("RELOAD_OK")
end
local ok,why=pcall(setup)
if not ok then print("SETUP_FAILED",why) pushcmd(function() quit() end,0.2) return end
local tries=0
local restore=user.diggers.restore
user.diggers.restore=function(x,y,singleId)
    if not singleId and x==sites[1][1] and y==sites[1][2] then tries=tries+1 end
    restore(x,y,singleId)
end
local function check(delay,f)
    pushcmd(function()
        local ok,why=pcall(f)
        if not ok then print("FAILED",delay,why) quit() end
    end,delay)
end
check(balance.weapon_respawn-0.5,function()
    assert(not at("weap_ram",128,64))
    assert(can_place_block(64,64,64,64) and can_place_block(128,64,64,64))
    user.diggers.restore(48,48)
    user.diggers.restore(112,48)
    local grid=walls()
    checkBlock(grid,{48,48},0)
    checkBlock(grid,{112,48},0)
end)
check(balance.weapon_respawn+0.5,function()
    assert(#objects_of_type("weap_ram")==20 and at("weap_ram",3136,64))
    takeRam(object("ram_carrier"))
    kill("ram_carrier")
end)
check(2*balance.weapon_respawn+1,function()
    assert(at("weap_ram",128,64) and #objects_of_type("weap_ram")==19)
    print("RAM_RESPAWN_OK")
end)
check(29,function()
    local grid=walls()
    assert(exists("forgotten") and not grid[looseY*65536+looseX])
    assert(exists("extra") and exists("loose3"))
    for _,p in ipairs(sites) do checkBlock(grid,p,0) end
    print("BEFORE_30_OK")
end)
local again
check(51,function()
    local grid=walls()
    assert(not exists("forgotten") and grid[looseY*65536+looseX])
    assert(not exists("extra") and exists("waiting"))
    checkBlock(grid,sites[1],0)
    checkBlock(grid,sites[2],0)
    local caches=0
    for i=3,#sites do
        local p=sites[i]
        assert(not exists("loose"..i))
        checkBlock(grid,p,4)
        local count=0
        for _,w in ipairs(block(grid,p[1],p[2])) do
            if w.on_destroy:find("single_use") then
                count=count+1
                local x,y=position(w)
                local kind=w.on_destroy:match('actor%("([^"]+)"')
                assert(not at(kind,x,y))
            end
        end
        assert(count<=1)
        if count==0 then again=p end
        caches=caches+count
    end
    print("RESTORED",#sites-2,"CACHES",caches,"ATTEMPTS",tries)
    assert(again and caches>0 and tries>=1 and tries<=5)
    assert(not exists("first") and not exists("second") and #objects_of_type("pu_health")==1)
    for _,w in ipairs(block(grid,again[1],again[2])) do damage(500,w) end
end)
local previous
check(52,function() previous=tries end)
check(62,function()
    print("RETRIES_OVER_10_SECONDS",tries-previous)
    assert(tries-previous==2)
    local grid=walls()
    checkBlock(grid,sites[1],0)
    checkBlock(grid,sites[2],0)
    kill("blocker")
    kill("untouched")
end)
check(68,function()
    local grid=walls()
    assert(not exists("waiting"))
    checkBlock(grid,sites[1],4)
    checkBlock(grid,sites[2],4)
    checkBlock(grid,again,0)
    print("UNBLOCKED_OK")
end)
check(103,function()
    local grid=walls()
    checkBlock(grid,again,4)
    -- Only the column outside the protected exit should return.
    checkBlock(grid,exit,2)
    assert(not grid[48*65536+208] and not grid[80*65536+208])
    assert(#objects_of_type("weap_ram")==19)
    print("DIGGERS_OK")
    quit()
end)
