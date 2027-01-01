-- One object with two versions (src/mesh/lodmath.hh): red, blue from 10 m, nothing
-- from 20 m. Shows, 40 updates each: red, blue with the camera moved, nothing
-- with the object turned edge on, blue turned back, nothing past 20 m, red,
-- blue with the object moved, nothing with it switched off.
-- The camera is higher for the first blue: the far half of the blob shadow is
-- behind the tile there. tests/boot/lod_colours.lua looks at the screen.
local n = 0
local function m(v) return FixedPoint.new(v) / 100 end
local function camera(z, y) Camera.SetPosition(Vec3.new(0, m(y or 0), m(z))) end

function onCreate(self)
    local seen = 0
    Entity.ForEach(function() seen = seen + 1 end)
    if seen ~= 1 or Entity.GetCount() ~= 1 then print("BOOT FAIL levels of detail: a script sees " .. seen .. " objects") end
end

function onUpdate(self)
    n = n + 1
    if n == 40 then camera(-8, -4) end
    if n == 80 then Entity.SetRotationY(self, FixedPoint.new(1) / 2) end
    if n == 120 then Entity.SetRotationY(self, FixedPoint.new(0)) end
    if n == 160 then camera(-20) end
    if n == 200 then camera(0) end
    if n == 240 then Entity.SetPosition(self, Vec3.new(0, 0, m(12))) end
    if n == 280 then Entity.SetActive(self, false) end
end
