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

local sites = {}
local function setup()
    loadmap("maps/diggers.map")
    assert(#objects_of_type("weap_ram")==19)
    local drops, med, booster = 0
    local grid = walls()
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
    grid=walls()
    for y=48,3100,160 do
        for x=48,3100,160 do
            local bricks=block(grid,x,y)
            local free=true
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
    single_use(actor("pu_health",b[1],b[2],{name="untouched"}))
    assert(not can_place_block(a[1]+16,a[2]+16,64,64))
    assert(not can_place_block(b[1]+16,b[2]+16,64,64))
    assert(not can_place_block(a[1]+16+90,a[2]+16,64,64))
    save("regrowth.sav")
    load("regrowth.sav")
    assert(exists("blocker") and exists("untouched"))
    print("RELOAD_OK")
end
local ok,why=pcall(setup)
if not ok then print("SETUP_FAILED",why) pushcmd(function() quit() end,0.2) return end
local tries=0
local restore=user.diggers.restore
user.diggers.restore=function(x,y)
    if x==sites[1][1] and y==sites[1][2] then tries=tries+1 end
    restore(x,y)
end
local function check(delay,f)
    pushcmd(function()
        local ok,why=pcall(f)
        if not ok then print("FAILED",delay,why) quit() end
    end,delay)
end
check(29,function()
    local grid=walls()
    for _,p in ipairs(sites) do checkBlock(grid,p,0) end
    print("BEFORE_30_OK")
end)
local again
check(51,function()
    local grid=walls()
    checkBlock(grid,sites[1],0)
    checkBlock(grid,sites[2],0)
    local caches=0
    for i=3,#sites do
        local p=sites[i]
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
    checkBlock(grid,sites[1],4)
    checkBlock(grid,sites[2],4)
    checkBlock(grid,again,0)
    print("UNBLOCKED_OK")
end)
check(103,function()
    checkBlock(walls(),again,4)
    print("DIGGERS_OK")
    quit()
end)
