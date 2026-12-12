-- Installed by Kopateli after it has selected the initial caches.
-- choose() shares the map's seeded sequence. The game saves user and the
-- command queue separately, so timers capture coordinates, not the RNG.
return function(choose, finds)
    local cell, clearance = 32, 64
    local dug = {}

    local function onBreak(x, y, kind)
        local script = string.format("user.diggers.dug(%d,%d)", x, y)
        if kind then
            script = script .. string.format('; single_use(actor("%s",%d,%d))', kind, x, y)
        end
        return script
    end

    local function schedule(x, y, delay)
        pushcmd(function() user.diggers.restore(x, y) end, delay)
    end

    local function restore(x, y)
        -- x,y is the centre of the upper left brick.
        if not can_place_block(x + cell/2, y + cell/2, 2*cell, clearance) then
            schedule(x, y, 5)
            return
        end

        local cache = choose(4) == 1 and choose(4)
        for i = 1, 4 do
            local px = x + (i-1)%2 * cell
            local py = y + math.floor((i-1)/2) * cell
            local kind = i == cache and finds[choose(#finds)]
            actor("wall_brick", px, py, {on_destroy=onBreak(px, py, kind)})
        end
    end

    local function key(x, y)
        return y * 65536 + x
    end

    local function destroyed(x, y)
        dug[key(x, y)] = true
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
    end

    user.diggers = {dug=destroyed, restore=restore}
    for _, wall in ipairs(objects_of_type("wall_brick")) do
        local x, y = position(wall)
        local drop = wall.on_destroy
        wall.on_destroy = onBreak(x, y) .. (drop == "" and "" or "; " .. drop)
    end
end
