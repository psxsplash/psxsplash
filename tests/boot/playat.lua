-- Watches the SPU for tests/boot/fixture-playat, run by pcsx-redux with -dofile: every
-- write to a voice's volume, and every key-on. The scene script sets voice 23's volume to
-- the number of the step it has just done; what the other voices hold then is checked here.
-- Volumes are in 1/1000 of the loudest one. The sounds are 2 m near, 12 m far up to step 47.
local MARKER, FULL = 23, 0x3fff
local volume, writes, keyed, side = {}, {}, 0, nil
for ch = 0, 23 do volume[ch], writes[ch] = { 0, 0 }, 0 end
local last, failed = 0, false
-- Where the engine works out a placed sound's volume: what steps 2 to 4 ran on voice 22.
local updater, updates = {}, {}
for ch = 0, 23 do updates[ch] = 0 end

local function fail(why)
    failed = true
    print('BOOT FAIL playat: ' .. why)
end

-- { voice, left, right }, and for a voice nothing may touch `still`.
local A, SQUARED, MIDDLE, BLIP = 22, 21, 20, 19
local ONE, TWO, ROCK = 22, 21, 20
local expected = {
    { { A, 1000, 1000 } },
    { { A, 500, 500 } },
    { { A, 100, 100 } },
    { { A, 0, 0 } },
    { { A, 0, 700 } },
    { { A, 700, 0 } },
    { { A, 186, 634 }, side = 101 },
    { { A, 500, 1000 } },
    { { A, 1000, 1000 } },
    { { A, 700, 205 }, side = 102 },
    { { A, 205, 700 }, side = 101 },
    { { A, 300, 300 } },
    { { SQUARED, 250, 250 } },
    { { MIDDLE, 700, 700 } },
    { keyed = 0 },
    { { BLIP, 1000, 1000 }, keyed = 1 },
    { { BLIP, 1000, 1000 } },
    { { BLIP, 1000, 0, still = true } },
    { { BLIP, 0, 0 } },
    { { BLIP, 1000, 1000 } },
    { { BLIP, 250, 250 } },
    { { BLIP, 500, 500 } },
    { { BLIP, 500, 500, still = true } },
    { { BLIP, 0, 750 } },
    { { BLIP, 375, 375 } },
    { { ONE, 1000, 1000 }, { TWO, 0, 700 } },
    { { ONE, 500, 500 }, { TWO, 700, 0 } },
    { { ROCK, 1000, 1000 } },
    { { ROCK, 500, 500 } },
    { { ROCK, 1000, 1000 } },
    { { ROCK, 700, 0 } },
    { { ROCK, 1000, 0, still = true } },
    { { ROCK, 1000, 0, still = true }, keyed = 0 },
    { { A, 588, 588 } },
    { { SQUARED, 800, 800 } },
    { { MIDDLE, 490, 980 } },
    { { BLIP, 500, 500 } },
    { { BLIP, 472, 342 } },
    { { A, 1000, 1000 } },
    { { SQUARED, 1000, 1000 } },
    { { SQUARED, 1000, 1000 } },
    { { MIDDLE, 1000, 0, still = true } },
    { { SQUARED, 1000, 0 } },
    { { A, 1000, 1000 } },
    { { A, 500, 500 } },
    { { A, 0, 700 }, { 5, 0, 700 } },
    { { A, 700, 0 }, { 5, 700, 0 }, song = 5 },
    { { 22, 500, 500 } },
    { { 21, 500, 500 } },
    { { 20, 500, 500 } },
    { { 19, 500, 500 } },
    { { 18, 500, 500 } },
    { { 17, 500, 500 } },
    { { 16, 500, 500 } },
}

local function step(n)
    if last == 0 and n ~= 1 then return end  -- the boot jingle
    if n == 101 or n == 102 then
        side = n
        return
    end
    if n ~= last + 1 then return fail('step ' .. n .. ' after ' .. last) end
    last = n
    local want, got = expected[n], {}
    for _, w in ipairs(want) do
        local l, r = volume[w[1]][1] * 1000 / FULL, volume[w[1]][2] * 1000 / FULL
        got[#got + 1] = string.format('voice %d %04x %04x', w[1], volume[w[1]][1], volume[w[1]][2])
        -- Places are whole raw units, 2.4 cm: 1.2% of near.
        if math.abs(l - w[2]) > 12 or math.abs(r - w[3]) > 12 then
            fail(string.format('step %d: voice %d at %d %d, not %d %d', n, w[1], l, r, w[2], w[3]))
        end
        -- One write is the start of the sound.
        if w.still and writes[w[1]] > keyed then fail('step ' .. n .. ': voice ' .. w[1] .. ' is still updated') end
    end
    for ch = 0, (want.song or 0) - 1 do
        if updates[ch] > 0 then
            fail('step ' .. n .. ": voice " .. ch .. ' is the song\'s, and still placed')
        end
    end
    if want.keyed and keyed ~= want.keyed then fail('step ' .. n .. ': ' .. keyed .. ' key-ons') end
    if want.side ~= side then fail('step ' .. n .. ': the other side of the screen') end
    -- The end of a sound ends its updates: its last ones came long before the marker.
    if n == 17 and writes[BLIP] > 30 then fail('the short sound never ended') end
    if n == 19 and writes[BLIP] < 50 then fail('the silent loop ended') end
    print(string.format('playat step %d: %s', n, table.concat(got, ', ')))
    for ch = 0, 23 do writes[ch], updates[ch] = 0, 0 end
    keyed, side = 0, nil
    if n == #expected and not failed then print('BOOT OK: playat') end
end

PCSX.HWEvents.arm('SPU')
listener = PCSX.Events.createEventListener('GPU::Vsync', function()
    local events, count = PCSX.HWEvents.read()
    PCSX.HWEvents.clear()
    for i = 0, count - 1 do
        local e = events[i]
        local address, value = e.payload[0], e.payload[1]
        if e.type == 0x502 then
            if e.payload[0] ~= 0 then keyed = keyed + 1 end
        elseif e.type == 0x501 and address >= 0x1f801c00 and address < 0x1f801d80 and address % 16 < 4 then
            local ch, right = math.floor((address - 0x1f801c00) / 16), address % 16 >= 2
            volume[ch][right and 2 or 1] = value
            if last >= 1 and last < 4 and ch == A then updater[e.pc] = true end
            if updater[e.pc] then updates[ch] = updates[ch] + 1 end
            writes[ch] = writes[ch] + (right and 1 or 0)
            if ch == MARKER and right and value > 0 then step(math.floor(value * 128 / FULL + 0.999)) end
        end
    end
end)
