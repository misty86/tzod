-- Four Bridges. Terrain and team spawns are part of the map file.
-- Only destructible objects and pickups are rebuilt between rounds.
return function(seed, last, rooms, sites)
    local randomState = (seed or 1) % 2147483646 + 1
    local function choose(n)
        randomState = randomState * 48271 % 2147483647
        return randomState % n + 1
    end
    local function place(kind, x, y, props)
        props = props or {}
        -- Barricades should stay on their tiles until broken.
        if kind == "crate" then props.M,props.I = 100,10000 end
        return actor(kind, 32*x+16, 32*y+16, props)
    end
    local function item(kind, x, y)
        single_use(place(kind, x, y))
    end

    -- Keep only numbers and strings in the saved state. The object that
    -- triggered on_destroy has already been removed when a game is loaded.
    local vaults
    local function open(index, side, slot)
        local vault = vaults[index]
        if not vault then return end
        local key = side * 10 + slot
        vault[key] = true
        if vault[key-1] or vault[key+1] then
            vaults[index] = nil
            item(vault.kind, vault.x, vault.y)
        end
    end
    local function room(x, y, radius, sides, material, kind)
        local index = #vaults+1
        vaults[index] = {x=x, y=y, kind=kind}
        for _,side in ipairs(sides) do
            local horizontal = side < 3
            local edge = (side%2 == 1 and -radius or radius)
            for slot=-1,1 do
                local px = x + (horizontal and slot or edge)
                local py = y + (horizontal and edge or slot)
                place(material, px, py, {on_destroy=string.format(
                    "user.bridges.open(%d,%d,%d)", index, side, slot)})
            end
        end
    end

    local function cache(x, y, material, loot, secret)
        for i=0,15 do
            local px,py = x+i%4,y+math.floor(i/4)
            local script = ""
            if i == secret then
                script = string.format("user.bridges.item('%s',%d,%d)",loot,px,py)
            end
            place(material,px,py,{on_destroy=script})
        end
    end
    local function reset()
        vaults = {}
        for _,d in ipairs({-1,1}) do
            local b = d < 0 and 12 or last-12
            for _,s in ipairs({-1,1}) do
                item("weap_minigun",b-4*d,b+2*s)
                item("weap_autocannon",b+2*s,b-4*d)
            end
        end

        -- Each bridge fort has a weapon and a booster. Shuffle the two
        -- rooms together on both teams' routes so neither side gets a head start.
        local guns = {"weap_rockets","weap_cannon","weap_plazma","weap_ripper","weap_zippo","weap_bfg"}
        for i=#guns,2,-1 do
            local j = choose(i)
            guns[i],guns[j] = guns[j],guns[i]
        end
        local rewards = {gun3=guns[3], gun4=guns[4]}
        for i,route in ipairs({"east","south"}) do
            local a,b = guns[i],"pu_booster"
            if choose(2)==1 then a,b=b,a end
            rewards[route.."A"],rewards[route.."B"] = a,b
        end
        for _,r in ipairs(rooms) do
            local x,y,radius,sides,material,kind = unpack(r)
            room(x,y,radius,sides,material,rewards[kind] or kind)
        end

        for _,site in ipairs(sites) do
            local material = choose(2)==1 and "crate" or "wall_brick"
            local rewards = {"pu_health","pu_booster",guns[choose(#guns)]}
            local loot,secret = rewards[choose(#rewards)],choose(16)-1
            cache(site[1],site[2],material,loot,secret)
            cache(last-3-site[1],last-3-site[2],material,loot,15-secret)
        end
    end
    user.bridges = {open=open, item=item, reset=reset}
    reset()
end
