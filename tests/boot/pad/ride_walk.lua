-- Pad driver for tests/boot/fixture-ride, run by pcsx-redux with -dofile: a walk
-- onto the Lift. The scene script does the rest.
local UP = 4
presses = {{UP, 0, 110}}
dofile(debug.getinfo(1, "S").source:sub(2):match("(.*/)") .. "presses.lua")
