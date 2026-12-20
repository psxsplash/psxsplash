-- On the crate of timeline-events.scene: at update 240, compares what the scene
-- script's onTimelineEvent logged (tlevents_check.lua) with the keys, by the
-- exported constants' names. Passes (BOOT OK: timeline events) when the events
-- came with their ids and args in order, the onComplete of the stopped cutscene
-- in between, and room 1 was hidden (room 0 not) when Alarm 250 came.
local n = 0
function onUpdate(self, dt)
    n = n + 1
    if n ~= 240 then return end
    local t = _G.TL
    if not t then
        Debug.Log("BOOT FAIL timeline events: the scene script did not start")
        return
    end
    local E = TimelineEvents
    local want = table.concat({ E.Door .. ":-7", E.Bell .. ":42", E.Alarm .. ":250", E.Door .. ":2", "done",
                                E.Bell .. ":9", E.Alarm .. ":5" }, " ")
    local got = table.concat(t.log, " ")
    local hidden = tostring(Room.IsVisible(1))
    if got == want and t.rooms == "true/false" and hidden == "false" then
        Debug.Log("TLEVENTS " .. got .. " rooms " .. t.rooms)
        Debug.Log("BOOT OK: timeline events")
    else
        Debug.Log("BOOT FAIL timeline events: got [" .. got .. "] want [" .. want .. "] rooms at Alarm 250 [" ..
                  t.rooms .. "] room 1 visible at the end " .. hidden)
    end
end
