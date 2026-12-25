-- A third-person rig without its camera (tests/boot/fixture-moveyaw): the player
-- faces +x all the time and walks by Player.SetMoveYaw. pad/moveyaw_walk.lua walks
-- it against the Step (3 x 3 m, 0.8 m high), jumps there, jumps again in the air,
-- walks along the Step and then walks by its own facing. Passes with "BOOT OK: moveyaw".
local step, failed = 0, false
local start, peak, x
local M = FixedPoint.new(1) / 100    -- a metre
local EAST = FixedPoint.new(1) / 2   -- yaw of +x

local function fail(what, got, want)
    if failed then return end
    failed = true
    Debug.Log("BOOT FAIL moveyaw: step " .. step .. " " .. what .. " is " .. tostring(got) .. ", not " .. tostring(want))
end

local function is(what, got, want)
    if got ~= want then fail(what, got, want) end
end

-- Within `off` tenths of a metre.
local function near(what, got, want, off)
    local d = got - want
    if d > M * off / 10 or d < M * -off / 10 then fail(what .. " in metres/100", got, want) end
end

local function yaw(what, got, want)
    if not got then return fail(what, got, want) end
    local d = got - want
    if d > FixedPoint.new(1) / 100 or d < FixedPoint.new(-1) / 100 then fail(what, got, want) end
end

local function direction(want) yaw("GetMoveDirection", Player.GetMoveDirection(), want) end

local steps = {
    function()    -- held against the Step
        local p = Player.GetPosition()
        direction(FixedPoint.new(0))
        near("x", p.x, start.x, 1)
        near("z", p.z, M * 4, 2)
        near("y", p.y, start.y, 1)
        is("IsGrounded", Player.IsGrounded(), true)
    end,
    function()    -- jumped against it and back down
        local p = Player.GetPosition()
        is("IsGrounded", Player.IsGrounded(), true)
        near("z", p.z, M * 4, 2)
        near("the jump's top", peak, start.y - M * 2, 2)
        is("GetMoveDirection", Player.GetMoveDirection(), nil)
        peak = p.y
    end,
    function()    -- jumped twice: once would be 2 m
        local p = Player.GetPosition()
        near("the jump's top", peak, p.y - M * 39 / 10, 5)
        is("IsGrounded", Player.IsGrounded(), true)
    end,
    function()    -- walked past its side
        local p = Player.GetPosition()
        direction(EAST)
        is("IsGrounded", Player.IsGrounded(), true)
        near("z", p.z, M * 4, 2)
        if p.x < M * 4 then fail("x", p.x, "past the Step") end
        x = p.x
        Player.SetMoveYaw(nil)
    end,
    function()    -- forward is where it faces again
        local p = Player.GetPosition()
        direction(EAST)
        if p.x < x + M then fail("x", p.x, "a metre further") end
        yaw("GetRotation", Player.GetRotation().y, EAST)
    end,
    function()
        is("GetMoveDirection", Player.GetMoveDirection(), nil)
        if not failed then Debug.Log("BOOT OK: moveyaw") end
    end,
}

function onCreate(self)
    start = Player.GetPosition()
    peak = start.y
    Player.SetRotation(Vec3.new(0, EAST, 0))
    Player.SetMoveYaw(0)
end

function onUpdate(self, dt)
    local y = Player.GetPosition().y
    if peak and y < peak then peak = y end
end

function onButtonPress(self, button)
    if button == Input.SELECT then
        step = step + 1
        if steps[step] then steps[step]() end
    elseif button == Input.CROSS and not Player.IsGrounded() then
        Player.SetVerticalSpeed(Player.GetProperty(PlayerProperty.JumpVelocity))
    end
end
