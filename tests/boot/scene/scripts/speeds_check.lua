-- The player and an agent, both set to 1 m/s (tests/boot/fixture-speeds), which is
-- 1.37 raw units a frame: a whole number of them would be 0.73 or 1.46 m/s.
-- pad/speeds_walk.lua holds Up. Once the player walks, both must go 3 m in 3 s.
-- Passes with "BOOT OK: speeds".
local M = FixedPoint.new(1) / 100    -- a metre
local hound, from, time, done

function onCreate(self)
    Player.SetMoveYaw(0)  -- +z
end

local function check(what, got)
    Debug.Log("SPEEDS " .. what .. " went " .. tostring(got) .. " of " .. tostring(M * 3))
    local d = got - M * 3
    if d > M * 15 / 100 or d < M * -15 / 100 then
        Debug.Log("BOOT FAIL speeds: " .. what .. " went " .. tostring(got) .. " in 3 s, not " .. tostring(M * 3))
        return false
    end
    return true
end

function onUpdate(self, dt)
    if done then return end
    if not from then
        if not Player.GetMoveDirection() then return end
        hound = Actor.Find("Hound")
        local h = Actor.GetPosition(hound)
        from = {z = Player.GetPosition().z, x = h.x}
        time = 0
        Agent.MoveTo(hound, Vec3.new(h.x + M * 9, h.y, h.z))
        return
    end
    time = time + dt
    if time < 90 * 4096 then return end  -- 4096 is a 30 fps frame
    done = true
    local player, agent = Player.GetPosition().z - from.z, Actor.GetPosition(hound).x - from.x
    if check("the player", player) and check("the agent", agent) then Debug.Log("BOOT OK: speeds") end
end
