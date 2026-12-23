-- Pad driver for tests/boot/fixture-storeys, run by pcsx-redux with -dofile:
-- {button, press, release} in vsyncs from vsync 600, on pad 1. Each press of
-- Select makes the scene script check a step.
local SELECT, UP, RIGHT, DOWN, LEFT, CROSS = 0, 4, 5, 6, 7, 14
local presses = {
    {UP, 0, 90}, {SELECT, 80, 84},
    {UP, 100, 150}, {CROSS, 106, 112}, {SELECT, 190, 194},
    {LEFT, 200, 330}, {SELECT, 320, 324},
    {CROSS, 340, 346}, {LEFT, 340, 420}, {SELECT, 430, 434},
    {DOWN, 440, 500}, {RIGHT, 510, 700}, {SELECT, 760, 764},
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
