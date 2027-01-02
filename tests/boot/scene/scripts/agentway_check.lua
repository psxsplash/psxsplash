-- On Hound in agentway.scene: three walks with Agent.MoveTo, the way measured. Around a pillar and across
-- the free floor it may be little longer than the straight line, whatever the nav regions look like.
-- Prints BOOT OK: agent way.
local legs = {
    { x = -5.5, z = -3.5 },                -- to the start
    { x = -1.5, z = -3.5, most = 1.25 },   -- around the pillar
    { x = 5.5, z = 4.5, most = 1.03 },         -- across the room
    { x = -5.5, z = 5.5, most = 1.03 },
}
local leg, n, way, from, last, hound = 0, 0, 0, nil, nil, nil

local function metres(a, b) return Vec3.length(Vec3.mul(Vec3.sub(a, b), 100)) end
local function flat(p) return Vec3.new(p.x, 0, p.z) end

local function go(self)
    leg = leg + 1
    local l = legs[leg]
    if not l then
        Debug.Log("BOOT OK: agent way")
        return
    end
    from, last, way, n = flat(Entity.GetPosition(self)), flat(Entity.GetPosition(self)), 0, 0
    Agent.MoveTo(hound, Vec3.new(l.x / 100, 0, l.z / 100))
end

function onTargetReached(self)
    local p = flat(Entity.GetPosition(self))
    way = way + metres(p, last)
    local straight = metres(p, from)
    Debug.Log("WAY " .. leg .. ": " .. way .. " m for " .. straight .. " m, at " .. p.x * 100 .. " " .. p.z * 100)
    local most = legs[leg].most
    if most and way > straight * most then Debug.Log("BOOT FAIL agent way " .. leg) end
    go(self)
end

function onUpdate(self, dt)
    if not hound then
        hound = Actor.Find("Hound")
        go(self)
        return
    end
    if not legs[leg] then return end
    n = n + 1
    -- Every tenth update: the steps in between are too short to add up well.
    if n % 10 == 0 then
        local p = flat(Entity.GetPosition(self))
        way, last = way + metres(p, last), p
    end
    if n == 900 then Debug.Log("BOOT FAIL agent way " .. leg .. ": not there after 900 updates") end
end
