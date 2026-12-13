-- Timeline events boot check (scene script of timeline-events.scene). Two rooms
-- (Room West 0, Room East 1) and three named events, ids not their list
-- positions: Door 3, Alarm 1, Bell 7. Cutscene Doors hides room 1 at frame 10
-- (room track) and fires Door -7 at 5, Alarm 250 at 20, Door 2 then Bell 9 at
-- 40 (Lua event track). Animation Ping fires Bell 42 at 8 and Alarm 99 at 15.
-- The Door 2 callback stops Doors (its onComplete logs "done") and plays Tail
-- (Alarm 5 at frame 0), and Bell 9, reached on the same frame, still comes; the
-- Bell 42 callback stops Ping, so Alarm 99 never fires. tlevents_crate.lua
-- compares the log by update 240.
local E = TimelineEvents
_G.TL = { log = {}, rooms = "" }

function onTimelineEvent(id, arg)
    local t = _G.TL
    t.log[#t.log + 1] = id .. ":" .. arg
    if id == E.Alarm and arg == 250 then
        t.rooms = tostring(Room.IsVisible(0)) .. "/" .. tostring(Room.IsVisible(1))
    elseif id == E.Door and arg == 2 then
        Cutscene.Stop()
        Cutscene.Play("Tail")
    elseif id == E.Bell and arg == 42 then
        Animation.Stop("Ping")
    end
end

function onSceneCreationEnd()
    if type(E) ~= "table" or E.Door ~= 3 or E.Alarm ~= 1 or E.Bell ~= 7 then
        Debug.Log("BOOT FAIL timeline events: constants " ..
                  (type(E) == "table" and (tostring(E.Door) .. "," .. tostring(E.Alarm) .. "," .. tostring(E.Bell)) or "missing"))
        _G.TL = nil
        return
    end
    if Room.IsVisible(0) ~= true or Room.IsVisible(1) ~= true then
        Debug.Log("BOOT FAIL timeline events: rooms hidden before the cutscene")
        _G.TL = nil
        return
    end
    Debug.Log("TLEVENTS start Door " .. E.Door .. " Alarm " .. E.Alarm .. " Bell " .. E.Bell)
    Cutscene.Play("Doors", { onComplete = function()
        local t = _G.TL
        t.log[#t.log + 1] = "done"
    end })
    Animation.Play("Ping")
end
