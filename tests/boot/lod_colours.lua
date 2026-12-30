-- Looks at the screen of tests/boot/fixture-lod, run by pcsx-redux with
-- -dofile: the colours have to come in the order scene/scripts/lod_check.lua
-- shows them, and neither version may be darkened by its own shadow.
local ffi = require 'ffi'
local want = 'red blue none blue none red blue none'
local vsync, seen, last, done = 0, {}, nil, false

local function look()
    local shot = PCSX.GPU.takeScreenShot()
    local pixels = ffi.cast('uint16_t*', shot.data.data)
    local reds, blues, darks = 0, 0, 0
    for i = 0, shot.width * shot.height - 1 do
        local p = pixels[i]
        local r, g, b = bit.band(p, 31), bit.band(bit.rshift(p, 5), 31), bit.band(bit.rshift(p, 10), 31)
        if r > 12 and g < 4 and b < 4 then reds = reds + 1 end
        if b > 12 and r < 4 and g < 4 then blues = blues + 1 end
        if math.max(r, b) > 7 and math.max(r, b) <= 12 and math.min(r, b) < 4 and g < 4 then darks = darks + 1 end
    end
    if darks > 0 then return 'dark' end
    if reds > 0 and blues > 0 then return 'both' end
    return reds > 0 and 'red' or blues > 0 and 'blue' or 'none'
end

listener = PCSX.Events.createEventListener('GPU::Vsync', function()
    vsync = vsync + 1
    if done or vsync % 5 ~= 0 then return end
    local now = look()
    if now ~= last and (now == 'red' or #seen > 0) then seen[#seen + 1] = now end
    last = now
    local got = table.concat(seen, ' ')
    if got == want then
        print('BOOT OK: levels of detail')
        done = true
    elseif want:sub(1, #got) ~= got or vsync > 2400 then
        print('BOOT FAIL levels of detail: ' .. got)
        done = true
    end
end)
