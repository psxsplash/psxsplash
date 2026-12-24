-- Pad driver for tests/boot/fixture-moveyaw, run by pcsx-redux with -dofile.
-- presses.lua plays the presses below. Each press of Select makes the scene
-- script check a step.
local SELECT, UP, RIGHT, CROSS = 0, 4, 5, 14
presses = {
    {UP, 0, 90}, {SELECT, 80, 84},
    {UP, 100, 160}, {CROSS, 106, 112}, {SELECT, 190, 194},
    {CROSS, 200, 206}, {CROSS, 220, 226}, {SELECT, 330, 334},
    {RIGHT, 340, 430}, {SELECT, 420, 424},
    {UP, 450, 480}, {SELECT, 475, 479},
    {SELECT, 500, 504},
}
dofile(debug.getinfo(1, "S").source:sub(2):match("(.*/)") .. "presses.lua")
