-- Pad driver for tests/boot/fixture-moveyaw, run by pcsx-redux with -dofile:
-- {button, press, release} in vsyncs from vsync 600, on pad 1. Each press of
-- Select makes the scene script check a step.
local SELECT, UP, RIGHT, CROSS = 0, 4, 5, 14
local presses = {
    {UP, 0, 90}, {SELECT, 80, 84},
    {UP, 100, 160}, {CROSS, 106, 112}, {SELECT, 190, 194},
    {CROSS, 200, 206}, {CROSS, 220, 226}, {SELECT, 330, 334},
    {RIGHT, 340, 430}, {SELECT, 420, 424},
    {UP, 450, 480}, {SELECT, 475, 479},
    {SELECT, 500, 504},
}
local vsync = 0
local pad = PCSX.SIO0.slots[1].pads[1]
listener = PCSX.Events.createEventListener("GPU::Vsync", function()
    vsync = vsync + 1
    for _, p in ipairs(presses) do
        if vsync == 600 + p[2] then pad.setOverride(p[1]) end
        if vsync == 600 + p[3] then pad.clearOverride(p[1]) end
    end
end)
