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
    -- Reserve junctions, never the interior of a building. Keep all 32 guns
    -- but only activate 25 starts, six per biome plus one extra.
    local starts={{},{},{},{}}
    local lanes={35,105,140,210,245,315}
    for row,y in ipairs(lanes) do
        for col,x in ipairs(lanes) do
            if (row>1 and row<6) or (col>1 and col<6) then
                local pool=starts[quadrant(x,y)]
                pool[#pool+1]={x-2,y}
                reward(x+2,y,draw(starters))
                -- The tank starts at x-2. Keep two clear tiles around its
                -- hull and reserve its weapon at x+2, not the next wall post.
                for a=x-4,x+2 do
                    for b=y-2,y+2 do reserved[key(a,b)]=true end
                end
            end
        end
    end
    local extra=random(4)
    for region,pool in ipairs(starts) do
        for n=1,(region==extra and 7 or 6) do
            local pos=draw(pool)
            place("respawn_point",pos[1],pos[2],{name=n==1 and markers[region] or "",dir=random(628)/100})
        end
    end
    -- The final square is centred on a grid intersection, not a tile centre.
    for x=fx-8,fx+7 do
        for y=fy-8,fy+7 do reserved[key(x,y)]=true end
    end

    -- 140 loose items, 32 junction guns, 24 caches and 12 sealed vaults.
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

    -- Two districts fit a 63x28 maze. Vary lane widths without moving
    -- the junctions in the plan or consuming extra map RNG draws.
    local mazeSites={}
    local function maze(x,y,vertical,items)
        local flipX,flipY=random(2)==1,random(2)==1
        local function lines(widths,shift)
            local t={[0]=0}
            for i=1,#widths do
                t[i]=t[i-1]+1+widths[1+(i-1+shift)%#widths]
            end
            return t
        end
        local variant=(seed or 1)+math.floor(x/block)+3*math.floor(y/block)
        local xs=lines({5,6,4,5,6,5,4,6,5,6},variant)
        -- Leave the two-tile buffer around starts on the adjoining street.
        local ys=lines({5,4,3,5,5},variant)
        local function world(a,b)
            if flipX then a=xs[10]-a end
            if flipY then b=ys[5]-b end
            a,b=a-14,b-14
            if vertical then a,b=b,a end
            return x+a,y+b
        end
        local function segment(i,j,down,door)
            local dx,dy=down and 0 or 1,down and 1 or 0
            local span=down and ys[j+1]-ys[j] or xs[i+1]-xs[i]
            -- Centre a three-cell door between posts, including tight lanes.
            local start=door and math.floor((span-4)/2)+random(1+span%2) or 0
            for d=0,span do
                local a,b=world(xs[i]+d*dx,ys[j]+d*dy)
                if d==0 or d==span then
                    if not reserved[key(a,b)] then place(concrete,a,b) end
                elseif not door or d<start or d>start+2 then
                    place(concrete,a,b)
                elseif d==start+1 then
                    place(down~=vertical and "sliding_door_v" or "sliding_door",a,b)
                end
                reserved[key(a,b)]=true
            end
        end
        -- Two open entrances at opposite corners, four more behind doors.
        for i=0,9 do
            if i~=0 then segment(i,0,false,i==5) end
            if i~=9 then segment(i,5,false,i==3) end
        end
        for j=0,4 do
            segment(0,j,true,j==2)
            segment(10,j,true,j==3)
        end
        -- Horizontal and vertical runs from the reference. Choose a shortcut
        -- through each long run without replacing the corners with gaps.
        local function run(i,j,down,n,shortcut)
            local gate=shortcut and random(n) or 0
            for k=1,n do
                segment(i,j,down,k==gate)
                if down then j=j+1 else i=i+1 end
            end
        end
        run(1,1,false,2,true)
        run(4,1,false,1)
        run(7,1,false,2,true)
        run(1,2,false,3,true)
        run(5,2,false,1)
        run(9,2,false,1)
        run(0,3,false,1)
        run(3,3,false,1)
        run(6,3,false,2,true)
        run(1,4,false,2,true)
        run(5,4,false,2,true)
        run(8,4,false,2)
        run(1,1,true,1)
        run(2,2,true,1)
        run(3,0,true,2,true)
        run(3,3,true,1)
        run(4,2,true,1)
        run(4,4,true,1)
        run(5,1,true,1)
        run(5,3,true,1)
        run(6,2,true,1)
        run(6,4,true,1)
        run(7,1,true,1)
        run(7,3,true,1)
        run(8,1,true,2,true)
        run(9,2,true,1)

        -- Spend the two districts' usual loot budget in recessed pockets.
        local pockets={{1,1},{2,2},{3,2},{6,3},{7,2},{8,1},{5,4},{9,2}}
        for n=1,items do
            local pocket=draw(pockets)
            local i,j=pocket[1],pocket[2]
            local a,b=world(math.floor((xs[i]+xs[i+1])/2),math.floor((ys[j]+ys[j+1])/2))
            local index=random(#loot)
            if n<=2 then
                for k=1,#loot do
                    if loot[index]:sub(1,3)=="pu_" then break end
                    index=index%#loot+1
                end
            end
            reward(a,b,table.remove(loot,index))
        end
    end

    local function chooseMazes(left,top,counts)
        local candidates={}
        local function free(x,y)
            local id=key(x,y)
            if landmarks[id] or vaults[id] then return false end
            if math.abs(x-half+0.5)<21 or math.abs(y-half+0.5)<21 then return false end
            return math.abs(x-fx+0.5)>21 or math.abs(y-fy+0.5)>21
        end
        for y=top+offset,top+half-1,block do
            for x=left+offset,left+half-1,block do
                if free(x,y) then
                    if x+block<left+half and free(x+block,y) then
                        candidates[#candidates+1]={x,y,false}
                    end
                    if y+block<top+half and free(x,y+block) then
                        candidates[#candidates+1]={x,y,true}
                    end
                end
            end
        end
        local pairsLeft=2
        while #candidates>0 and pairsLeft>0 do
            local pair=draw(candidates)
            local x,y,vertical=pair[1],pair[2],pair[3]
            local a,b=key(x,y),key(x+(vertical and 0 or block),y+(vertical and block or 0))
            if not mazeSites[a] and not mazeSites[b] then
                mazeSites[a],mazeSites[b]=true,true
                maze(x,y,vertical,draw(counts)+draw(counts))
                pairsLeft=pairsLeft-1
            end
        end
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
        -- Check the footprint before emitting any walls. Near a bank or the
        -- final junction shrink the whole plan, never clip an individual room.
        local function fits(r)
            for x=cx-r,cx+r do
                for y=cy-r,cy+r do
                    local dx,dy=math.abs(x-half+0.5),math.abs(y-half+0.5)
                    if dx<7 or dy<7 or (dx<12 and dy<12) or reserved[key(x,y)] then return false end
                end
            end
            return true
        end
        local radius=13
        while radius>=9 and not fits(radius) do radius=radius-1 end

        -- One wall per shared edge. Each additional room gets a door to a
        -- previously connected neighbour. Two exits lead to different streets.
        local function building(cols,rows,r)
            local doors={}
            local function door(a,b,vertical)
                local da,db=vertical and 0 or 1,vertical and 1 or 0
                for d=-1,1 do doors[key(a+da*d,b+db*d)]=true end
                for i=1,rotation do a,b,da,db=-b,a,-db,da end
                for d=-1,1 do reserved[key(cx+a+da*d,cy+b+db*d)]=true end
                place(da==0 and "sliding_door_v" or "sliding_door",cx+a,cy+b)
            end
            local function lines(n)
                local t={-r}
                for i=1,n-1 do t[i+1]=math.floor(2*r*i/n+0.5)-r+random(3)-2 end
                t[n+1]=r
                return t
            end
            local xs,ys=lines(cols),lines(rows)
            local function mid(t,i) return math.floor((t[i]+t[i+1])/2)+random(3)-2 end
            door(-r,mid(ys,1),true)
            door(r,mid(ys,rows),true)
            for j=1,rows do
                for i=1,cols do
                    if i>1 and (j==1 or random(2)==1) then
                        door(xs[i],mid(ys,j),true)
                    elseif j>1 then
                        door(mid(xs,i),ys[j],false)
                    end
                end
            end
            for _,x in ipairs(xs) do
                for y=-r,r do
                    if not doors[key(x,y)] then tile(concrete,x,y) end
                end
            end
            for _,y in ipairs(ys) do
                for x=-r,r do
                    if not doors[key(x,y)] then tile(concrete,x,y) end
                end
            end
            -- Cover in the middle of large halls, clear of the door tracks.
            if cols==1 then
                for j=1,rows do
                    local y=math.floor((ys[j]+ys[j+1])/2)
                    rect(brick,-4,y-1,4,y)
                    rect("crate",-3,y+1,-2,y+1)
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
        elseif radius<9 then
            -- Keep the four approaches to the central island open.
            rect(brick,-4,-1,4,0)
            rect("crate",-3,1,-2,1)
        elseif site=="factory" or site=="fort" or (not site and layout==1) then
            building(radius>=12 and 3 or 2,2,radius)
        elseif site=="base" or site=="village" or (not site and layout==2) then
            building(2,random(2),radius)
        elseif site=="depot" or layout==3 then
            building(1,1,math.min(radius,random(4)+8))
        else
            -- Long sightlines across the middle, solid L-shaped cover at
            -- opposite edges, no one-cell gaps between stacks and walls.
            local r=radius
            for s=-1,1,2 do
                for x=-r,1 do
                    tile(concrete,s*x,s*r)
                    tile(brick,s*x,s*(r-1))
                end
                for y=4,r-2 do
                    tile(concrete,-s*r,s*y)
                    tile(brick,-s*(r-1),s*y)
                end
                for x=-5,-4 do
                    for y=r-3,r-2 do tile("crate",s*x,s*y) end
                end
                if layout==6 and r>=12 then rect("wood",s*7,-s*6,s*7+3,-s*6+3) end
            end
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
        local layouts={1,1,1,1,2,2,2,2,3,3,3,3,5,5,5,5,5,5,5,5,5,5,6,6,6}
        local counts={}
        for i=1,25 do counts[i]=i<=10 and 2 or 1 end
        local left,top=(region-1)%2*half,math.floor((region-1)/2)*half
        chooseVaults(region,left,top)
        chooseMazes(left,top,counts)
        for y=top+offset,top+half-1,block do
            for x=left+offset,left+half-1,block do
                if not mazeSites[key(x,y)] then district(x,y,draw(layouts),draw(counts)) end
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
