-- A loft over a floor (tests/boot/fixture-storeys): its edges hold the player,
-- although the floor 3.1 m below runs on past them. A Step on it is a platform,
-- 0.8 m high. Only the loft's right edge is in a Nav walk-off zone.
-- pad/storeys_walk.lua walks the player around. Passes with "BOOT OK: storeys".
local step, failed = 0, false
local start
local M = FixedPoint.new(1) / 100    -- a metre

local function fail(what, got, want)
    if failed then return end
    failed = true
    Debug.Log("BOOT FAIL storeys: step " .. step .. " " .. what .. " is " .. tostring(got) .. ", not " .. tostring(want))
end

-- Within a fifth of a metre.
local function near(what, got, want)
    local d = got - want
    if d > M / 5 or d < M / -5 then fail(what .. " in metres/100", got, want) end
end

-- On the ground, `up` tenths of a metre above the loft.
local function stands(up)
    if not Player.IsGrounded() then fail("IsGrounded", false, true) end
    near("y", Player.GetPosition().y, start.y - M * up / 10)
end

local steps = {
    function()    -- walked against the Step, the floor below in the gap
        stands(0)
        near("z", Player.GetPosition().z, M * 17 / 10)
    end,
    function()    -- jumped onto it
        stands(8)
    end,
    function()    -- walked off its side, on to the loft's edge
        stands(0)
        near("x", Player.GetPosition().x, M * -9 / 10)
    end,
    function()    -- jumped against that edge
        stands(0)
        near("x", Player.GetPosition().x, M * -9 / 10)
    end,
    function()    -- walked off the edge in the zone
        stands(-31)
        if Player.GetPosition().x < M * 41 / 10 then fail("x", Player.GetPosition().x, "past the loft") end
        if not failed then Debug.Log("BOOT OK: storeys") end
    end,
}

function onCreate(self)
    start = Player.GetPosition()
end

function onButtonPress(self, button)
    if button ~= Input.SELECT then return end
    step = step + 1
    Debug.Log("storeys " .. step .. ": " .. tostring(Player.GetPosition().x) .. " " .. tostring(Player.GetPosition().y) .. " " .. tostring(Player.GetPosition().z))
    if steps[step] then steps[step]() end
end
