-- The scene script of roomgap.scene: keeps what onRoomChange is told for
-- roomgap_check.lua, two digits a call, 9 for nil.
local log = 0

function onRoomChange(old, new)
    log = log * 100 + (old or 9) * 10 + (new or 9)
    Persist.Set("rooms", log)
end
