-- On an empty object of rooms.scene: three rooms in a row without portals. Hall
-- has the player, Dark (red crate) starts hidden, Yard behind it (green crate)
-- is always drawn. Prints BOOT OK: rooms.
local n, failed = 0, false

local function check(ok, what)
    if not ok then
        failed = true
        Debug.Log("BOOT FAIL rooms: " .. what)
    end
end

function onUpdate(self, dt)
    n = n + 1
    if n == 2 then
        check(Room.Count() == 3, "there are " .. Room.Count() .. " rooms")
        check(Room.GetCurrent() == 0, "the camera is not in the first room")
        check(Room.IsVisible(0), "the first room starts hidden")
        check(not Room.IsVisible(1), "the second room does not start hidden")
        check(Room.IsVisible(2), "the third room starts hidden")
    elseif n == 300 then
        Room.SetVisible(1, true, true)
        check(Room.IsVisible(1), "the second room stays hidden")
        if not failed then Debug.Log("BOOT OK: rooms") end
    end
end
