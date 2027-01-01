-- The camera for tests/boot/shadowholes.lua: above the floor, looking straight down on the
-- shadows of three cards, then from the side, where the shadows are cut in depth.
local n = 0

local function m(metres) return FixedPoint.new(metres) / 100 end

function onCreate(self)
    Camera.FollowPsxPlayer(false)
    Camera.SetRotation(Vec3.new(FixedPoint.new(-1) / 2, 0, 0))
    Camera.SetPosition(Vec3.new(m(1) / 2, m(-5), 0))
end

function onUpdate(self, dt)
    n = n + 1
    if n == 60 then
        Camera.SetRotation(Vec3.new(FixedPoint.new(-1) / 4, 0, 0))
        Camera.SetPosition(Vec3.new(m(1) / 2, m(-2), m(-5) / 2))
    end
end
