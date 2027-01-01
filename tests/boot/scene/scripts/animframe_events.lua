-- The timeline events of tests/boot/fixture-animframe, counted for animframe_check.lua.
_G.RIDE_EVENTS = {0, 0, 0}
function onTimelineEvent(id) _G.RIDE_EVENTS[id] = _G.RIDE_EVENTS[id] + 1 end
