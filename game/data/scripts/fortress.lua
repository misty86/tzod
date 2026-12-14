return function(core, rooms, doors)
    local function place(kind, x, y, props)
        return actor(kind, 32*x+16, 32*y+16, props or {})
    end

    local function reset()
        local x, y = unpack(core)
        local hp = 5 * balance.default_health * balance.base_health
        place("user_object", x, y, {name="fortress_core", texture="turret_platform",
            health=hp, max_health=hp})

        -- Keep one tile of clearance around the two-tile platform.
        for dx=-4,4 do
            for dy=-4,4 do
                if math.max(math.abs(dx), math.abs(dy)) >= 2 then
                    place("wall_brick", x+dx, y+dy)
                end
            end
        end
        for _,door in ipairs(doors) do
            place("wall_brick", door[1], door[2])
        end
        for _,room in ipairs(rooms) do
            single_use(place(room[3], room[1], room[2]))
        end
    end
    user.fortress = {reset=reset}
    reset()
end
