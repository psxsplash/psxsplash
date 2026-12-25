-- Pad driver for tests/boot/fixture-interact, run by pcsx-redux with -dofile:
-- from vsync 240, every 40 vsyncs, press Circle then (20 vsyncs later)
-- Triangle on pad 1, each held for 6 vsyncs. The scene script counts them.
local CIRCLE, TRIANGLE = 13, 12
local vsync = 0
local pad = PCSX.SIO0.slots[1].pads[1]
listener = PCSX.Events.createEventListener("GPU::Vsync", function()
    vsync = vsync + 1
    if vsync < 240 then return end
    local t = (vsync - 240) % 40
    if t == 0 then pad.setOverride(CIRCLE) end
    if t == 6 then pad.clearOverride(CIRCLE) end
    if t == 20 then pad.setOverride(TRIANGLE) end
    if t == 26 then pad.clearOverride(TRIANGLE) end
end)
