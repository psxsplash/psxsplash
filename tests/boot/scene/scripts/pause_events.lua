-- Scene script of pause.scene: counts the timeline events by id for pause_check.lua.
_G.PAUSE_EVENTS = { 0, 0, 0 }
function onTimelineEvent(id) _G.PAUSE_EVENTS[id] = _G.PAUSE_EVENTS[id] + 1 end
