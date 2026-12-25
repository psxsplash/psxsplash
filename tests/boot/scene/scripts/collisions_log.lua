-- Logs the events of the objects in collisions.scene for collisions_check.lua.
local function name(object)
    for _, n in ipairs({"Shot", "Enemy", "Decoy", "Crate", "Ball"}) do
        if Entity.Find(n) == object then return n end
    end
    return tostring(object)
end

function onCollision(self, other)
    _G.HITS = _G.HITS .. "+" .. name(self) .. ">" .. name(other) .. " "
    if _G.ONE_HIT and self == Entity.Find("Shot") then Entity.SetActive(self, false) end
end

function onCollisionEnd(self, other)
    _G.HITS = _G.HITS .. "-" .. name(self) .. ">" .. name(other) .. " "
end

function onCollideWithPlayer(self) _G.HITS = _G.HITS .. "p" .. name(self) .. " " end

function onLeaveWalkable(self) _G.HITS = _G.HITS .. "w" .. name(self) .. " " end
