-- Pad driver for tests/boot/fixture-storeys, run by pcsx-redux with -dofile.
-- presses.lua plays the presses below. Each press of Select makes the scene
-- script check a step.
local SELECT, UP, RIGHT, DOWN, LEFT, CROSS = 0, 4, 5, 6, 7, 14
presses = {
    {UP, 0, 90}, {SELECT, 80, 84},
    {UP, 100, 150}, {CROSS, 106, 112}, {SELECT, 190, 194},
    {LEFT, 200, 330}, {SELECT, 320, 324},
    {CROSS, 340, 346}, {LEFT, 340, 420}, {SELECT, 430, 434},
    {DOWN, 440, 500}, {RIGHT, 510, 700}, {SELECT, 760, 764},
}
dofile(debug.getinfo(1, "S").source:sub(2):match("(.*/)") .. "presses.lua")
