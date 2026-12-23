-- Getting onto and off a platform (tests/boot/fixture-platform). The Step is a
-- static collider with "platform" on, 3 x 3 m and 0.8 m high, z 4.5 to 7.5 and
-- x 0.1 to 3.1. pad/platform_jump.lua walks the player against it, jumps onto it,
-- walks off its side, walks back against that side and jumps too short.
-- Passes with "BOOT OK: platform".
local step, failed = 0, false
local start
local M = FixedPoint.new(1) / 100    -- a metre

local function fail(what, got, want)
    if failed then return end
    failed = true
    Debug.Log("BOOT FAIL platform: step " .. step .. " " .. what .. " is " .. tostring(got) .. ", not " .. tostring(want))
end

-- Within a fifth of a metre.
local function near(what, got, want)
    local d = got - want
    if d > M / 5 or d < M / -5 then fail(what .. " in metres/100", got, want) end
end

-- On the ground, `up` tenths of a metre above the floor.
local function stands(up)
    if not Player.IsGrounded() then fail("IsGrounded", false, true) end
    near("y", Player.GetPosition().y, start.y - M * up / 10)
end

local steps = {
    function()    -- walked against it
        stands(0)
        near("z", Player.GetPosition().z, M * 4)
    end,
    function()    -- jumped onto it
        stands(8)
        if Player.GetPosition().z < M * 5 then fail("z", Player.GetPosition().z, "on the Step") end
    end,
    function()    -- walked off its side
        stands(0)
        if Player.GetPosition().x < M * 35 / 10 then fail("x", Player.GetPosition().x, "beside the Step") end
    end,
    function()    -- walked back against it
        stands(0)
        near("x", Player.GetPosition().x, M * 36 / 10)
    end,
    function()    -- jumped too short
        stands(0)
        near("x", Player.GetPosition().x, M * 36 / 10)
        if not failed then Debug.Log("BOOT OK: platform") end
    end,
}

function onCreate(self)
    start = Player.GetPosition()
end

function onButtonPress(self, button)
    if button ~= Input.SELECT then return end
    step = step + 1
    if steps[step] then steps[step]() end
end
