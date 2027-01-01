-- A wall of compact meshes (src/mesh/compactmesh.hh), red until update 120, when
-- Entity.SetUVs moves every tile to the blue half of the texture.
-- tests/boot/compact_colours.lua looks at the screen.
local n = 0

function onUpdate(self)
    n = n + 1
    if n ~= 120 then return end
    for i = 1, 15 do Entity.SetUVs(Entity.Find("Tile " .. i), {16, 0}) end
end
