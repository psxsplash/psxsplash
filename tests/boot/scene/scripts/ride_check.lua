-- A platform that moves (tests/boot/fixture-ride). The Lift is a static collider
-- with "platform" on, 3 x 3 m and 0.2 m high, that follows the path "Rail": 1.5 m
-- up, then 3 m to the left. pad/ride_walk.lua walks the player onto it. It has to
-- stay where it stands on the Lift all the way, a jump included, and to fall when the Lift is
-- switched off. Passes with "BOOT OK: ride".
local M = FixedPoint.new(1) / 100    -- a metre
local lift, start, last, offset
local jumped = false
local state, frames, failed = "walk", 0, false

local function fail(text)
    if not failed then Debug.Log("BOOT FAIL ride: " .. state .. ", frame " .. frames .. ": " .. text) end
    failed = true
end

local function near(what, got, want, within)
    local d = got - want
    if d > within or d < -within then fail(what .. " is " .. got._raw .. " / 4096, not " .. want._raw) end
end

local function enter(next)
    state, frames = next, 0
end

function onCreate(self)
    lift = Entity.Find("Lift")
    last = Player.GetPosition()
end

function onUpdate(self, dt)
    local p = Player.GetPosition()
    frames = frames + 1
    if not start and frames == 5 then start = p end    -- down on the floor by now
    if not start then return end
    if state == "walk" then
        -- On it, and standing still. Y points down.
        if p.y < start.y - M / 10 and p.z == last.z and frames > 30 then
            near("y", p.y, start.y - M / 5, M / 20)
            offset = Vec3.sub(p, Entity.GetPosition(lift))
            Path.Start("Rail")
            enter("ride")
        elseif frames > 900 then
            fail("never on the Lift, z " .. p.z .. ", y " .. p.y .. " from " .. start.y)
            enter("end")
        end
    elseif state == "ride" then
        local at = Entity.GetPosition(lift)
        -- The Lift is a frame ahead here: 5 cm at 1.5 m/s.
        near("x", p.x - at.x, offset.x, M / 8)
        -- A jump on the way to the left comes down on the same spot of it.
        if frames == 110 then Player.SetVerticalSpeed(M * 4) end
        local jumps = frames > 109 and frames < 150
        if jumps and not Player.IsGrounded() then jumped = true end
        if not jumps then near("y", p.y - at.y, offset.y, M / 8) end
        near("z", p.z - at.z, offset.z, M / 20)
        if not jumps and not Player.IsGrounded() then fail("in the air") end
        if not Path.IsRunning("Rail") and frames > 30 then enter("there") end
    elseif state == "there" and frames == 10 then
        if not jumped then fail("no jump") end
        near("x", p.x, last.x, 0)
        near("y", p.y, start.y - FixedPoint.new(17) / 1000, M / 20)
        near("way to the left", start.x - p.x, FixedPoint.new(3) / 100, M / 20)
        Entity.SetActive(lift, false)
        enter("fall")
    elseif state == "fall" and frames == 60 then
        near("y", p.y, start.y, M / 50)
        if not failed then Debug.Log("BOOT OK: ride") end
        enter("end")
    end
    last = p
end
