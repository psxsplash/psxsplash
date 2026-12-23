-- Pad driver for tests/boot/fixture-platform, run by pcsx-redux with -dofile:
-- {button, press, release} in vsyncs from vsync 600, on pad 1. Each press of
-- Select makes the scene script check a step.
local SELECT, UP, RIGHT, LEFT, CROSS = 0, 4, 5, 7, 14
local presses = {
    {UP, 0, 90}, {SELECT, 80, 84},
    {UP, 100, 160}, {CROSS, 106, 112}, {SELECT, 190, 194},
    {RIGHT, 200, 260}, {SELECT, 290, 294},
    {LEFT, 300, 360}, {SELECT, 350, 354},
    {CROSS, 400, 406}, {LEFT, 430, 436}, {SELECT, 490, 494},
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
