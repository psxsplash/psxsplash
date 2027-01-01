-- Pad driver for tests/boot/fixture-speeds, run by pcsx-redux with -dofile: Up, held for 5 s.
local UP = 4
presses = {{UP, 0, 300}}
dofile(debug.getinfo(1, "S").source:sub(2):match("(.*/)") .. "presses.lua")
