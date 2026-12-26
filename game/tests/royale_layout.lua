-- Run from repository root with Lua 5.1. Pass a seed count to stress the
-- generator, and optionally a file name to export the first layout.
local generate=dofile("game/data/scripts/battle_royale.lua")
local out=arg[2] and assert(io.open(arg[2],"w"))
local map,starts,doors,final,counts,paired
local function key(x,y) return y*350+x end
function single_use() end
function actor(kind,x,y,props)
    x,y=math.floor(x/32),math.floor(y/32)
    local name=props and props.name or ""
    if out then out:write(kind," ",x," ",y," ",name,"\n") end
    counts[kind]=(counts[kind] or 0)+1
    if name=="battle_final" then final={x,y} end
    if kind=="user_sprite" then return end
    if kind=="respawn_point" then starts[#starts+1]={x,y} end
    -- Only a maze spans the road between two adjacent districts.
    if kind=="wall_concrete" and (x%35==0 or y%35==0) then
        local u,v=math.floor(x/35)*35,math.floor(y/35)*35
        local w,h=x%35==0 and 35 or 0,y%35==0 and 35 or 0
        local pair={u-w,v-h,w,h}
        paired[key(u,v)]=pair
        paired[key(u-w,v-h)]=pair
    end
    local function put(a,b)
        assert(a>=0 and a<350 and b>=0 and b<350)
        assert(not map[key(a,b)],kind.." overlaps "..tostring(map[key(a,b)]).." at "..a..","..b)
        map[key(a,b)]=kind
    end
    if kind=="sliding_door" or kind=="sliding_door_v" then
        local dx=kind=="sliding_door" and 1 or 0
        doors[#doors+1]={x,y,dx,1-dx}
        for d=-1,1 do put(x+d*dx,y+d*(1-dx)) end
    else put(x,y) end
end
local minDoors,maxDoors=1000,0
for seed=1,tonumber(arg[1]) or 1 do
    map,starts,doors,final,counts={},{},{},nil,{}
    paired={}
    generate(seed)
    if out then out:close() out=nil end
    assert(#starts==25 and #doors>0 and final)
    minDoors,maxDoors=math.min(minDoors,#doors),math.max(maxDoors,#doors)
    local function solid(x,y)
        local k=map[key(x,y)]
        return k=="wall_concrete" or k=="wall_brick" or k=="crate" or k=="water"
    end
    for _,p in ipairs(starts) do
        assert(map[key(p[1]+4,p[2])]:match("^weap_"))
        for x=p[1]-2,p[1]+2 do
            for y=p[2]-2,p[2]+2 do
                local k=map[key(x,y)] or ""
                assert(not solid(x,y) and not k:match("^sliding"))
            end
        end
    end
    for x=final[1]-8,final[1]+7 do
        for y=final[2]-8,final[2]+7 do assert(not solid(x,y)) end
    end
    for _,door in ipairs(doors) do
        local x,y,a,b=unpack(door)
        for s=-1,1,2 do
            assert(map[key(x+2*s*a,y+2*s*b)]=="wall_concrete",
                "missing door post on seed "..seed.." at "..(x+2*s*a)..","..(y+2*s*b))
            for j=-1,1 do
                for d=1,2 do assert(not solid(x+s*b*d+j*a,y+s*a*d+j*b)) end
            end
        end
    end
    -- Flood each building from the district perimeter. A driving node
    -- needs the four surrounding tiles free (a hull is wider than a tile).
    local checked={}
    local mazeCount=0
    for _,door in ipairs(doors) do
        local left,top=math.floor(door[1]/35)*35,math.floor(door[2]/35)*35
        local w,h=0,0
        local pair=paired[key(left,top)]
        if pair then left,top,w,h=unpack(pair) end
        local id=key(left,top)
        if not checked[id] then
            if pair then
                mazeCount=mazeCount+1
                local pickups,gateCount=0,0
                for x=left+3,left+31+w do
                    for y=top+3,top+31+h do
                        local k=map[key(x,y)] or ""
                        if k:match("^pu_") then pickups=pickups+1 end
                        if k:match("^sliding") then gateCount=gateCount+1 end
                    end
                end
                assert(gateCount==12*3 and pickups>=2,"maze doors or rewards on seed "..seed)
            end
            local free={}
            -- Rooms near a river use a smaller footprint than a paired maze.
            -- Keep the flood's starting node on dry ground in either case.
            local pad=pair and 2 or 3
            for y=top+pad,top+35-pad+h do
                for x=left+pad,left+35-pad+w do
                    if not (solid(x,y) or solid(x-1,y) or solid(x,y-1) or solid(x-1,y-1)) then
                        free[key(x,y)]=true
                    end
                end
            end
            local queue={key(left+(left==175 and 4 or pad),top+(top==175 and 4 or pad))}
            assert(free[queue[1]],"blocked starting node")
            free[queue[1]]=nil
            local i=1
            local offsets={1,-1,350,-350}
            while queue[i] do
                for _,d in ipairs(offsets) do
                    local node=queue[i]+d
                    if free[node] then
                        free[node]=nil
                        queue[#queue+1]=node
                    end
                end
                i=i+1
            end
            assert(not next(free),"unreachable room on seed "..seed.." in district "..left..","..top)
            checked[id]=true
        end
    end
    assert(mazeCount>=4,"not enough mazes")
end
print("OK",arg[1],"layouts, 25 players, doors",minDoors,maxDoors)
