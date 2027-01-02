-- Looks at tests/boot/fixture-oddtexels, run by pcsx-redux with -dofile: three cells of a sheet, 13 texels wide,
-- as UI images and as sprites, flipped and not. Every pixel has to be the texel that belongs there.
local ffi = require 'ffi'
local vsync, over = 0, false

-- mkoddtexels.py draws the sheet by this.
local function texel(cell, x, y)
    local i = (13 * cell + x + 3 * y + 5 * cell) % 13
    return 2 * i + 4 + (7 * i % 13 * 2 + 3) * 32 + (5 * i % 13 * 2 + 3) * 1024
end
local rows = {{'image', 20}, {'sprite', 40}, {'sprite flipped in X', 60, true}, {'sprite flipped in Y', 80, false, true},
              {'sprite flipped in X and Y', 100, true, true}}

listener = PCSX.Events.createEventListener('GPU::Vsync', function()
    vsync = vsync + 1
    if over or vsync < 30 then return end
    local shot = PCSX.GPU.takeScreenShot()
    if shot.width < 320 then return end
    local pixels = ffi.cast('uint16_t*', shot.data.data)
    local function at(x, y) return bit.band(pixels[y * shot.width + x], 0x7fff) end
    local wrong, first = 0, nil
    for _, r in ipairs(rows) do
        for cell = 0, 2 do
            for y = 0, 12 do
                for x = 0, 12 do
                    local want = texel(cell, r[3] and 12 - x or x, r[4] and 12 - y or y)
                    local got = at(20 + 20 * cell + x, r[2] + y)
                    if got ~= want then
                        wrong = wrong + 1
                        first = first or string.format('%s, cell %d, pixel %d,%d is %04x, not %04x', r[1], cell, x, y, got, want)
                    end
                end
            end
        end
    end
    if wrong == 0 then
        print('BOOT OK: odd texels')
        over = true
    elseif vsync > 900 then
        print('BOOT FAIL odd texels: ' .. wrong .. ' pixels, the first: ' .. first)
        over = true
    end
end)
