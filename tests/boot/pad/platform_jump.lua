-- Pad driver for tests/boot/fixture-platform, run by pcsx-redux with -dofile.
-- presses.lua plays the presses below. Each press of Select makes the scene
-- script check a step.
local SELECT, UP, RIGHT, LEFT, CROSS = 0, 4, 5, 7, 14
presses = {
    {UP, 0, 90}, {SELECT, 80, 84},
    {UP, 100, 160}, {CROSS, 106, 112}, {SELECT, 190, 194},
    {RIGHT, 200, 260}, {SELECT, 290, 294},
    {LEFT, 300, 360}, {SELECT, 350, 354},
    {CROSS, 400, 406}, {LEFT, 430, 436}, {SELECT, 490, 494},
}
dofile(debug.getinfo(1, "S").source:sub(2):match("(.*/)") .. "presses.lua")
