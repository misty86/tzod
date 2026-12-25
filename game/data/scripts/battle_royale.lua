-- Four 175-tile regions, each with 25 districts. Every peer uses the map seed.
return function(seed)
    local size, block = 350, 35
    local offset = math.floor(block/2)
    local half = size/2
    local state = (seed or 1) % 2147483646 + 1
    local function random(n)
        state = state * 48271 % 2147483647
        return state % n + 1
    end
    local function choose(list)
        return list[random(#list)]
    end
    local function draw(list)
        return table.remove(list, random(#list))
    end
    local function place(kind, x, y, props)
        if props then return actor(kind, 32*x+16, 32*y+16, props) end
        return actor(kind, 32*x+16, 32*y+16)
    end
    -- Deal without replacement. Keep the same single RNG draw per gun so a
    -- balance change doesn't move the terrain or the other rewards for a seed.
    local starters, weapons = {}, {}
    local function stock(kind, atSpawn, elsewhere)
        for i=1,atSpawn do starters[#starters+1]=kind end
        for i=1,elsewhere do weapons[#weapons+1]=kind end
    end
    stock("weap_rockets",    4, 8)
    stock("weap_autocannon", 3, 7)
    stock("weap_cannon",     3, 7)
    stock("weap_plazma",     4, 9)
    stock("weap_gauss",      2, 4)
    stock("weap_ram",        2, 5)
    stock("weap_bfg",        3, 7)
    stock("weap_ripper",     4, 9)
    stock("weap_minigun",    4, 8)
    stock("weap_zippo",      3, 8)
    assert(#starters == 32 and #weapons == 48 + 12 + 12)
    local bonuses = {"pu_health", "pu_booster", "pu_shield", "pu_shock", "pu_health"}
    local function key(x,y) return y*size+x end
    local reserved = {}
    local function reward(x,y,kind)
        reserved[key(x,y)] = true
        single_use(place(kind,x,y))
    end

    -- Six-tile rivers. The crossings line up with streets between districts,
    -- and the final arena straddles the intersection on a single open island.
    local function river(x,y,along)
        if along >= half-12 and along < half+12 then return end
        local lane = (along+offset)%block-offset
        if lane >= -5 and lane < 5 and along >= 6 and along < size-6 then
            local rail = lane == -5 or lane == 4
            place("user_sprite",x,y,{texture=rail and "concrete_wall3" or "concrete_wall1",layer=1})
        else
            place("water",x,y)
        end
        reserved[key(x,y)] = true
    end
    for i=0,size-1 do
        for j=half-3,half+2 do
            river(j,i,i)
            river(i,j,i)
        end
    end

    -- The four named starts also locate the matching terrain for the renderer.
    local regions = {"battle_royale","battle_grass","battle_winter","battle_metal"}
    local markers = {}
    for i=1,4 do markers[i]=draw(regions) end
    local function quadrant(x,y)
        return 1 + math.floor(x/half) + 2*math.floor(y/half)
    end
    -- Each biome has one signature complex. Put the depot in a different
    -- district and leave the roads between all five clear.
    local landmarks={}
    local signature={battle_royale="base", battle_metal="factory",
        battle_grass="village", battle_winter="fort"}
    local depotRegion=random(4)
    for i=1,4 do
        local x,y=(i-1)%2*half,math.floor((i-1)/2)*half
        local a,b=choose({52,122}),choose({52,122})
        landmarks[key(x+a,y+b)]=signature[markers[i]]
        if i==depotRegion then landmarks[key(x+half-1-a,y+half-1-b)]="depot" end
    end

    -- The last circle always closes on an open road junction, away from water.
    local function finishAxis() return choose({105,140,210,245}) end
    local fx,fy=finishAxis(),finishAxis()
    actor("user_sprite",fx*32,fy*32,{name="battle_final",texture="royale_pixel",layer=1})
    local ox,oy = random(7)-4,random(7)-4
    for row=0,5 do
        for col=0,5 do
            if (row>0 and row<5) or (col>0 and col<5) then
                local x,y=35+56*col+ox,35+56*row+oy
                local region=quadrant(x,y)
                place("respawn_point",x,y,{name=markers[region] or "",dir=random(628)/100})
                markers[region]=nil
                for a=x-5,x+5 do
                    for b=y-5,y+5 do reserved[key(a,b)]=true end
                end
                reward(x+4,y,draw(starters))
            end
        end
    end

    -- 140 loose items, 32 starter guns, 24 caches and 12 sealed vaults.
    -- All rolls, including hidden contents, happen at map creation on every peer.
    local loot = {}
    for i=1,48 do loot[#loot+1]=draw(weapons) end
    for i=1,59 do loot[#loot+1]=choose(bonuses) end
    for i=1,33 do loot[#loot+1]="pu_ammo" end
    local brick, concrete = "wall_brick", "wall_concrete"
    local caches = {}
    for i=1,4 do caches[i]={crate={},wall_brick={}} end
    -- Exclude spawn clearings and special sites. A one-tile buffer around
    -- each 15x15 vault keeps all four possible approaches accessible.
    local vaults = {}
    local function chooseVaults(region,left,top)
        local choices={}
        for cy=top+offset,top+half-1,block do
            for cx=left+offset,left+half-1,block do
                local clear=not landmarks[key(cx,cy)]
                for x=cx-8,cx+8 do
                    for y=cy-8,cy+8 do
                        if reserved[key(x,y)] then clear=false end
                    end
                end
                if clear then choices[#choices+1]=key(cx,cy) end
            end
        end
        for n=1,3 do vaults[draw(choices)]="vault_"..region.."_"..n end
    end

    local function district(cx,cy,layout,itemCount)
        local rotation=random(4)-1
        local region=quadrant(cx,cy)
        local function tile(kind,a,b)
            for i=1,rotation do a,b=-b,a end
            local x,y=cx+a,cy+b
            -- Leave four clear tiles along both banks so a tank can turn onto any bridge.
            if (x>=half-7 and x<half+7) or (y>=half-7 and y<half+7) then return end
            if (x>=half-12 and x<half+12 and y>=half-12 and y<half+12) or reserved[key(x,y)] then return end
            reserved[key(x,y)]=true
            local candidates=caches[region][kind]
            if candidates then
                candidates[#candidates+1]={x,y}
            else
                place(kind,x,y)
            end
        end
        local function rect(kind,x1,y1,x2,y2)
            for x=x1,x2 do
                for y=y1,y2 do tile(kind,x,y) end
            end
        end
        local function room(x,y,r)
            for d=-r,r do
                tile(brick,x+d,y-r)
                tile(concrete,x+d,y+r)
                if math.abs(d)>2 then
                    tile(concrete,x-r,y+d)
                    tile(brick,x+r,y+d)
                end
            end
        end

        local site=landmarks[key(cx,cy)]
        if site then
            place("user_sprite",cx,cy,{name="site_"..site,texture="turret_platform",layer=1})
        end
        local vault=vaults[key(cx,cy)]
        if vault then
            -- Only the three gate bricks can be breached. Removing the two
            -- neighbours with kill() does not fire their on_destroy scripts.
            for d=-7,7 do
                tile(concrete,d,-7)
                if math.abs(d)>1 then tile(concrete,d,7) end
                if math.abs(d)<7 then
                    tile(concrete,-7,d)
                    tile(concrete,7,d)
                end
            end
            -- No pickup objects or AI targets exist inside until the breach.
            for x=cx-6,cx+6 do
                for y=cy-6,cy+6 do reserved[key(x,y)]=true end
            end
            local lootScript=""
            for i,kind in ipairs({choose(bonuses),draw(weapons),choose(bonuses)}) do
                lootScript=lootScript..string.format("single_use(actor('%s',%d,%d));",
                    kind,32*(cx+(i-2)*3)+16,32*cy+16)
            end
            for i=1,3 do
                local a,b=i-2,7
                for j=1,rotation do a,b=-b,a end
                local x,y=cx+a,cy+b
                reserved[key(x,y)]=true
                local open=""
                for j=1,3 do
                    if j~=i then open=open.."kill('"..vault.."_"..j.."');" end
                end
                place(brick,x,y,{name=vault.."_"..i,on_destroy=open..lootScript})
            end
        elseif site=="base" then
            -- Two barracks, fortified perimeter and a central parade ground.
            for s=-1,1,2 do
                room(s*7,0,4)
                for t=-1,1,2 do
                    for d=3,11 do tile(concrete,s*d,t*11) end
                    for d=7,10 do tile(brick,s*11,t*d) end
                    rect("crate",s*6,t*7,s*6+2,t*7+1)
                end
            end
        elseif site=="factory" then
            -- Long parallel production lines, broken walls and machinery.
            for x=-9,9,6 do
                local y=x%12==3 and -11 or -4
                rect(concrete,x,y,x+1,y+14)
                rect(brick,x-1,y+3,x-1,y+6)
                rect("crate",x, y==-11 and 8 or -9,x+1,y==-11 and 9 or -8)
            end
        elseif site=="fort" then
            -- Four bastions with gaps in the curtain walls and an inner keep.
            for s=-1,1,2 do
                for t=-1,1,2 do
                    room(8*s,8*t,3)
                    for d=3,7 do
                        tile(concrete,s*d,t*10)
                        tile(brick,s*10,t*d)
                    end
                end
            end
            room(0,0,3)
        elseif site=="village" then
            for s=-1,1,2 do
                room(s*7,-7,4)
                room(s*7,7,3)
                rect("wood",s*10,-1,s*10+1,1)
                rect("crate",s*6,0,s*6+1,0)
            end
            rect("wood",-1,8,1,10)
        elseif site=="depot" then
            room(0,0,11)
            for x=-8,8,5 do
                rect("crate",x,-8,x+1,-4)
                rect("crate",x,4,x+1,8)
            end
            rect(brick,-4,-1,-4,1)
            rect(brick,4,-1,4,1)
        elseif layout==1 then
            -- Divided warehouse with two entrances and a breakable partition.
            room(0,0,11)
            rect(brick,0,-10,0,-3)
            rect(brick,0,3,0,10)
            rect("crate",-8,-8,-6,-7)
            rect("crate",6,7,8,8)
        elseif layout==2 then
            room(-6,-6,5)
            room(6,6,5)
            rect(brick,3,-10,10,-9)
            rect(concrete,-10,8,-4,9)
            rect("crate",-9,4,-7,5)
            rect("crate",6,-6,8,-5)
        elseif layout==3 then
            -- Alternating openings make a traversable zigzag.
            for x=-10,10,5 do
                local gap=(x%10==0) and -6 or 6
                for y=-11,11 do
                    if math.abs(y-gap)>2 then tile(y%6==0 and brick or concrete,x,y) end
                end
            end
            rect("crate",-8,8,-7,9)
            rect("crate",7,-9,8,-8)
        elseif layout==4 then
            -- Staggered L-shaped cover around a clear courtyard.
            for a=-1,1,2 do
                for b=-1,1,2 do
                    for d=4,11 do
                        tile(concrete,a*d,b*10)
                        tile(brick,a*10,b*d)
                    end
                    rect("crate",a*6,b*6,a*6+1,b*6+1)
                end
            end
            rect(brick,-1,-1,1,1)
        else
            -- Groves with two shelters and stacks of movable crates.
            for i=1,6 do
                local x,y=random(19)-11,random(19)-11
                rect("wood",x,y,x+3,y+3)
            end
            rect(brick,-11,-11,-10,-3)
            rect(concrete,9,3,10,11)
            rect("crate",-7,-10,-5,-9)
            rect("crate",5,9,7,10)
        end

        -- Select a free tile with a one-tile buffer on every side.
        local function clear(x,y)
            -- Avoid narrow pockets where a warehouse meets the bank.
            if (x>=half-8 and x<half+8) or (y>=half-8 and y<half+8) then return false end
            for a=x-1,x+1 do
                for b=y-1,y+1 do
                    if reserved[key(a,b)] then return false end
                end
            end
            return true
        end
        for n=1,itemCount do
            local start=random(25*25)-1
            local found=false
            for offset=0,25*25-1 do
                local i=(start+offset)%(25*25)
                local x,y=cx+i%25-12,cy+math.floor(i/25)-12
                if clear(x,y) then
                    reward(x,y,draw(loot))
                    found=true
                    break
                end
            end
            assert(found, "No free reward location")
        end
    end

    for region=1,4 do
        local layouts={1,1,1,1,1,1,2,2,2,2,2,2,3,3,3,4,4,4,4,4,4,5,5,5,5}
        local counts={}
        for i=1,25 do counts[i]=i<=10 and 2 or 1 end
        local left,top=(region-1)%2*half,math.floor((region-1)/2)*half
        chooseVaults(region,left,top)
        for y=top+offset,top+half-1,block do
            for x=left+offset,left+half-1,block do
                district(x,y,draw(layouts),draw(counts))
            end
        end
        -- A movable crate must release the pickup where it breaks.
        local rewards={}
        for i=1,3 do
            rewards[#rewards+1]=draw(weapons)
            rewards[#rewards+1]=choose(bonuses)
        end
        for _,kind in ipairs({"crate",brick}) do
            local sites=caches[region][kind]
            local remaining=3
            for i,site in ipairs(sites) do
                local props
                if remaining>0 and random(#sites-i+1)<=remaining then
                    local name="cache_"..region.."_"..kind.."_"..remaining
                    local item=draw(rewards)
                    remaining=remaining-1
                    props={name=name,on_destroy=string.format(
                        "local x,y=position('%s'); single_use(actor('%s',x,y))",name,item)}
                end
                place(kind,site[1],site[2],props)
            end
        end
    end
end
