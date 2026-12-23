-- One object with two versions (src/lodmath.hh): red, blue from 10 m, nothing
-- from 20 m. Shows, 40 updates each: red, blue, nothing, red with the camera
-- moved, blue with the object moved, nothing with it switched off.
-- tests/boot/lod_colours.lua looks at the screen.
local n = 0
local function m(v) return FixedPoint.new(v) / 100 end
local function camera(z) Camera.SetPosition(Vec3.new(0, 0, m(z))) end

function onUpdate(self)
    n = n + 1
    if n == 40 then camera(-8) end
    if n == 80 then camera(-20) end
    if n == 120 then camera(0) end
    if n == 160 then Entity.SetPosition(self, Vec3.new(0, 0, m(12))) end
    if n == 200 then Entity.SetActive(self, false) end
end
