-- Installed by Kopateli after it has selected the initial caches.
-- choose() shares the map's seeded sequence. The game saves user and the
-- command queue separately, so timers capture coordinates, not the RNG.
return function(choose, finds)
    local cell, clearance = 32, 64
    local dug = {}
    local starts = {}

    local function prepareRam(ram, x, y)
        -- The pickup timer owns the replacement. The carried copy must never
        -- return a second time when the tank dies or changes weapons.
        single_use(ram)
        ram.on_pickup = string.format("user.diggers.takeRam(%d,%d)", x, y)
    end

    local function takeRam(x, y)
        pushcmd(function()
            prepareRam(actor("weap_ram", x, y), x, y)
        end, balance.weapon_respawn)
    end

    -- Each starting ram is on the same row as its spawn, up to three cells
    -- away. Reserve the passage and a margin for the exits even after pickup.
    local spawns = objects_of_type("respawn_point")
    -- A permanent map marker for bots, also present in saved games.
    spawns[1].name = "diggers_spawn"
    local margin = 3*cell
    for _, ram in ipairs(objects_of_type("weap_ram")) do
        local x, y = position(ram)
        for _, spawn in ipairs(spawns) do
            local sx, sy = position(spawn)
            if y == sy and math.abs(x-sx) <= 3*cell then
                starts[#starts+1] = {left=math.min(sx,x)-margin, right=math.max(sx,x)+margin, y=y}
                prepareRam(ram, x, y)
                break
            end
        end
    end

    local function nearStart(cx, cy, half)
        for _, start in ipairs(starts) do
            if cx+half > start.left and cx-half < start.right and math.abs(cy-start.y) < half+margin then
                return true
            end
        end
        return false
    end

    local function key(x, y)
        return y * 65536 + x
    end

    local function onBreak(x, y, kind)
        local script = string.format("user.diggers.dug(%d,%d)", x, y)
        if kind then
            script = script .. string.format('; single_use(actor("%s",%d,%d))', kind, x, y)
        end
        return script
    end

    local function schedule(x, y, delay, singleId)
        pushcmd(function() user.diggers.restore(x, y, singleId) end, delay)
    end

    local function restore(x, y, singleId)
        -- A single may have joined a square and even been dug out again.
        if singleId and dug[key(x,y)] ~= singleId then return end
        local side = singleId and cell or 2*cell
        local offset = (side-cell)/2
        local cx, cy = x+offset, y+offset
        if nearStart(cx, cy, side/2) then return end
        local fits, weapons = can_place_block(cx, cy, side, clearance, true)
        if not fits then
            schedule(x, y, 5, singleId)
            return
        end

        if singleId then dug[key(x,y)] = nil end
        if weapons then
            for _, weapon in ipairs(weapons) do kill(weapon) end
        end
        -- Same expected cache density for an isolated brick as for a square.
        local count = singleId and 1 or 4
        local cache = choose(16/count) == 1 and choose(count)
        for i = 1, count do
            local px = x + (i-1)%2 * cell
            local py = y + math.floor((i-1)/2) * cell
            local kind = i == cache and finds[choose(#finds)]
            actor("wall_brick", px, py, {on_destroy=onBreak(px, py, kind)})
        end
    end

    local nextId = 0
    local function destroyed(x, y)
        if nearStart(x, y, cell/2) then return end
        nextId = nextId + 1
        dug[key(x, y)] = nextId
        -- The last brick can be any of the four corners. Reserve all four
        -- cells immediately so overlapping squares cannot both be scheduled.
        for top = y-cell, y, cell do
            for left = x-cell, x, cell do
                local a, b = key(left, top), key(left+cell, top)
                local c, d = key(left, top+cell), key(left+cell, top+cell)
                if dug[a] and dug[b] and dug[c] and dug[d] then
                    dug[a], dug[b], dug[c], dug[d] = nil, nil, nil, nil
                    schedule(left, top, 29 + choose(21))
                    return
                end
            end
        end
        -- Narrow tunnels and odd edges may never complete a 2x2 square.
        schedule(x, y, 29 + choose(21), nextId)
    end

    user.diggers = {dug=destroyed, restore=restore, takeRam=takeRam}
    for _, wall in ipairs(objects_of_type("wall_brick")) do
        local x, y = position(wall)
        local drop = wall.on_destroy
        wall.on_destroy = onBreak(x, y) .. (drop == "" and "" or "; " .. drop)
    end

    -- Fill unused land on the 100x100 map after its rivers and landmarks
    -- have been randomized. Bridges and trees have no collision bodies.
    local reserved = {}
    for _, kind in ipairs({"user_sprite", "wood"}) do
        for _, obj in ipairs(objects_of_type(kind)) do
            local x, y = position(obj)
            reserved[key(x,y)] = true
        end
    end
    for y = 1, 98 do
        for x = 1, 98 do
            local px, py = (x+0.5)*cell, (y+0.5)*cell
            if not reserved[key(px,py)] and not nearStart(px,py,cell/2)
                and can_place_block(px,py,cell,clearance) then
                actor("wall_brick", px, py, {on_destroy=onBreak(px,py)})
            end
        end
    end
end
