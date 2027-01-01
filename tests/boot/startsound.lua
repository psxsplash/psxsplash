-- Watches the SPU for tests/boot/fixture-startsound, run by pcsx-redux with -dofile: the
-- scene script sets voice 21's volume to 1, then to 2, and the two sounds that started
-- with the scene must have these volumes then, in 1/1000 of the loudest one.
local MARKER, FULL = 21, 0x3fff
local expected = {
    { [23] = 1000, [22] = 500 },  -- the Fire a metre away, 2 m near; the Hum at the camera, at half volume
    { [23] = 500, [22] = 500 },   -- the Fire 7 m away, 12 m far
}
local volume, last, failed = {}, 0, false
for ch = 0, 23 do volume[ch] = { 0, 0 } end

local function step(n)
    if n ~= last + 1 then return end  -- the boot jingle before it, a write of the same volume after
    last = n
    for ch, want in pairs(expected[n]) do
        local l, r = volume[ch][1] * 1000 / FULL, volume[ch][2] * 1000 / FULL
        print(string.format('startsound step %d: voice %d at %d %d', n, ch, l, r))
        -- Places are whole raw units, 2.4 cm: 1.2% of near.
        if math.abs(l - want) > 12 or math.abs(r - want) > 12 then
            failed = true
            print(string.format('BOOT FAIL startsound: step %d: voice %d at %d %d, not %d', n, ch, l, r, want))
        end
    end
    if n == #expected and not failed then print('BOOT OK: startsound') end
end

PCSX.HWEvents.arm('SPU')
listener = PCSX.Events.createEventListener('GPU::Vsync', function()
    local events, count = PCSX.HWEvents.read()
    PCSX.HWEvents.clear()
    for i = 0, count - 1 do
        local e = events[i]
        local address, value = e.payload[0], e.payload[1]
        if e.type == 0x501 and address >= 0x1f801c00 and address < 0x1f801d80 and address % 16 < 4 then
            local ch, right = math.floor((address - 0x1f801c00) / 16), address % 16 >= 2
            volume[ch][right and 2 or 1] = value
            if ch == MARKER and right and value > 0 then step(math.floor(value * 128 / FULL + 0.999)) end
        end
    end
end)
