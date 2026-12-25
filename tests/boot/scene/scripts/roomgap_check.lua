-- On an object of roomgap.scene: West and East are rooms 10 m either side of
-- a bridge that is in none, and Closet, the smallest room, is 20 m from it. The
-- player is put on each floor in turn. Prints BOOT OK: roomgap.
local n, failed = 0, false
local where = {[60] = {10, 0}, [90] = {20, 0}, [120] = {10, 0}, [150] = {10, 20}, [180] = {0, 0}}
local current = {[50] = 0, [80] = nil, [110] = 1, [140] = nil, [170] = 2, [200] = 0}

local function metres(m) return FixedPoint.new(m) / 100 end

function onUpdate(self, dt)
    n = n + 1
    local w = where[n]
    if w then Player.SetPosition(Vec3.new(metres(w[1]), -metres(18) / 10, metres(w[2]))) end
    if n % 30 == 20 and n >= 50 and n <= 200 and Room.GetCurrent() ~= current[n] then
        failed = true
        Debug.Log("BOOT FAIL roomgap: update " .. n .. " is in room " .. tostring(Room.GetCurrent()))
    end
    if n == 201 and not failed then
        -- 0 to nil, nil to 1, 1 to nil, nil to 2, 2 to 0.
        local log = Persist.Get("rooms")
        if log == 991199220 then Debug.Log("BOOT OK: roomgap")
        else Debug.Log("BOOT FAIL roomgap: " .. tostring(log)) end
    end
end
