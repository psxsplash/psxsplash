-- Plays a pad driver's `presses` on pad 1: {button, press, release} in vsyncs
-- from vsync 600. The drivers end with
--   dofile(debug.getinfo(1, "S").source:sub(2):match("(.*/)") .. "presses.lua")
local vsync = 0
local pad = PCSX.SIO0.slots[1].pads[1]
listener = PCSX.Events.createEventListener("GPU::Vsync", function()
    vsync = vsync + 1
    for _, p in ipairs(presses) do
        if vsync == 600 + p[2] then pad.setOverride(p[1]) end
        if vsync == 600 + p[3] then pad.clearOverride(p[1]) end
    end
end)
