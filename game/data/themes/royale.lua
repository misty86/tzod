-- The standard ground, walls and trees come from scripts/textures.lua.
local function walls(theme, top)
    return {
        file = "themes/" .. theme .. "/walls.tga",
        content = {
            [theme .. "_brick"] = {right=128, bottom=64, xframes=4, yframes=2},
            [theme .. "_concrete"] = {top=top, right=128, bottom=top+32, xframes=4}
        }
    }
end

return {
    -- An opaque white texel for the tactical map and the player beacon.
    {file="textures/particles/particles.tga", content={
        royale_pixel={left=199, top=167, right=200, bottom=168, xpivot=0, ypivot=0}}},
    {file="themes/bridges/water.tga", content={water={xframes=8, yframes=8}}},
    {file="themes/eart/bg.tga", content={royale_soil={}}},
    {file="themes/grass/bg.tga", content={grass_ground={}}},
    {file="themes/winter/flat.tga", content={winter_ground={}}},
    {file="themes/winter/drifts.tga", content={winter_drifts={}}},
    {file="themes/metal/bg.tga", content={metal_ground={}}},
    walls("grass",80), walls("winter",64), walls("metal",64),
    {file="themes/winter/wood.tga", content={
        winter_wood={left=16, top=16, right=112, bottom=112, xframes=3, yframes=3}}},
    {file="themes/metal/wood.tga", content={
        metal_wood={left=16, top=16, right=112, bottom=112, xframes=3, yframes=3}}}
}
