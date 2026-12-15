-- On Hound in agent.scene: Hound follows Bone with Agent.SetTarget. It must
-- reach Bone once and stay quiet while it sits there (SetTarget again every
-- frame must not re-arm it), then reach it a second time after Bone is moved
-- away. Prints BOOT OK: agents.
local n, reached, failed, hound, bone = 0, 0, false, nil, nil

local function fail(why)
    failed = true
    Debug.Log("BOOT FAIL agents: " .. why)
end

function onTargetReached(self)
    reached = reached + 1
    Debug.Log("AGENT reached " .. reached .. " at update " .. n)
end

function onUpdate(self, dt)
    n = n + 1
    if n == 1 then
        hound, bone = Actor.Find("Hound"), Actor.Find("Bone")
        if Agent.SEEK ~= 2 or Agent.CUSTOM ~= 7 then fail("state constants") end
    end
    if n < 240 then Agent.SetTarget(hound, bone) end
    if n == 240 then
        if reached ~= 1 then fail(reached .. " arrivals before the move") end
        -- 6 m along X, well past twice the 1.56 m stop distance.
        local p = Actor.GetPosition(bone)
        Actor.SetPosition(bone, Vec3.new(p.x + FixedPoint.new(6) / 100, p.y, p.z))
    elseif n == 480 then
        if reached ~= 2 then fail(reached .. " arrivals") end
        if not failed then Debug.Log("BOOT OK: agents") end
    end
end
