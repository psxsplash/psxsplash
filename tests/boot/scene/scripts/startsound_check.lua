-- Props that play their clip from the start of the scene, without a script of their own
-- (tests/boot/fixture-startsound). This one only moves the camera and the Fire, and sets
-- the volume of a voice of its own to tell tests/boot/startsound.lua, which reads the
-- voices' volumes from the outside, what to look at.
local function at(x, y, z)
    return Vec3.new(FixedPoint.new(x) / 100, FixedPoint.new(y) / 100, FixedPoint.new(z) / 100)
end
local n, mark = 0, nil

function onCreate(self)
    Camera.FollowPsxPlayer(false)
    Camera.SetPosition(at(0, 0, 0))
    Camera.SetRotation(Vec3.new(0, 0, 0))
end

function onUpdate(self, dt)
    n = n + 1
    if n == 30 then
        -- Voices are given from 23 down: the Fire has 23, the Hum 22, and Far Blip none.
        mark = Audio.Play("mark", 0)
        if mark ~= 21 then
            Debug.Log("BOOT FAIL startsound: voice " .. tostring(mark) .. " is the first free one, not 21")
        end
    elseif n == 35 then
        Audio.SetVolume(mark, 1)
    elseif n == 40 then
        Entity.SetPosition(Entity.Find("Fire"), at(0, 0, 7))
    elseif n == 45 then
        Audio.SetVolume(mark, 2)
    end
end
