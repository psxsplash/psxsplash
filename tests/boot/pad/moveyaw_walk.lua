-- Pad driver for tests/boot/fixture-moveyaw, run by pcsx-redux with -dofile.
-- presses.lua plays the presses below. Each press of Select makes the scene
-- script check a step. Presses last 9 to 15 vsyncs: a Lua garbage collection can take
-- about 10, and a shorter press inside one is never seen.
local SELECT, UP, RIGHT, CROSS = 0, 4, 5, 14
presses = {
    {UP, 0, 95}, {SELECT, 78, 92},
    {UP, 100, 160}, {CROSS, 106, 118}, {SELECT, 185, 199},
    {CROSS, 202, 216}, {CROSS, 220, 234}, {SELECT, 330, 339},
    {RIGHT, 342, 440}, {SELECT, 420, 434},
    {UP, 450, 495}, {SELECT, 475, 489},
    {SELECT, 510, 524},
}
dofile(debug.getinfo(1, "S").source:sub(2):match("(.*/)") .. "presses.lua")
