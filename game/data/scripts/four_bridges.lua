-- Four Bridges. The map contains the permanent terrain and team spawns.
return function(seed, last, lanes, rooms, doors, sites)
    local randomState = (seed or 1) % 2147483646 + 1
    local function choose(n)
        randomState = randomState * 48271 % 2147483647
        return randomState % n + 1
    end
    local function place(kind, x, y, props)
        return actor(kind, 32*x+16, 32*y+16, props or {})
    end
    local function item(kind, x, y)
        single_use(place(kind, x, y))
    end

    -- Save the number of unbroken bricks, never a reference to a destroyed actor.
    local caches
    local function breakBrick(index)
        local cache = caches[index]
        cache.left = cache.left - 1
        if cache.left == 0 and cache.kind then
            local site = sites[index]
            item(cache.kind, site[1]+0.5, site[2]+0.5)
        end
    end

    local function reset()
        for _,lane in ipairs(lanes) do
            item("weap_minigun",30,lane)
            item("weap_minigun",last-30,last-lane)
            item("weap_autocannon",lane,30)
            item("weap_autocannon",last-lane,last-30)
        end

        local guns = {"weap_rockets","weap_cannon","weap_plazma","weap_ripper","weap_zippo","weap_bfg"}
        local rewards = {gun1=table.remove(guns,choose(#guns))}
        rewards.gun2 = guns[choose(#guns)]
        for _,room in ipairs(rooms) do
            local x,y,kind = unpack(room)
            item(rewards[kind] or kind,x,y)
        end
        for _,door in ipairs(doors) do
            place("wall_brick",door[1],door[2])
        end

        -- Sample without replacement, using the same round seed on every peer.
        caches = {}
        local bonuses = {"pu_health","pu_booster","pu_shield","pu_shock"}
        local remaining = 5
        for i,site in ipairs(sites) do
            local cache = {left=4}
            if choose(#sites-i+1) <= remaining then
                cache.kind = bonuses[choose(#bonuses)]
                remaining = remaining - 1
            end
            caches[i] = cache
            local script = string.format("user.bridges.breakBrick(%d)",i)
            for dx=0,1 do
                for dy=0,1 do
                    place("wall_brick",site[1]+dx,site[2]+dy,{on_destroy=script})
                end
            end
        end
    end
    user.bridges = {breakBrick=breakBrick, reset=reset}
    reset()
end
