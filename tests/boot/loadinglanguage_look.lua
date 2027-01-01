-- Measures the texts of the loading screens of tests/boot/fixture-loadinglanguage,
-- run by pcsx-redux with -dofile: how wide each is in every language, in the
-- order its script goes through them.
local ffi = require 'ffi'
-- Characters of each loading screen: the default before a script ran, fr, it,
-- de, which has no texts and shows the default's, and the default again.
local lengths = {2, 5, 3, 2, 2}
local vsync, step, shown, wrong = 0, 1, false, 'no loading screen seen'

-- First and last column with a bright pixel, eight lines from y on.
local function ink(pixels, width, y)
    local x0, x1 = 999, -1
    for row = y, y + 7 do
        for x = 0, width - 1 do
            if bit.band(pixels[row * width + x], 31) > 20 then x0, x1 = math.min(x0, x), math.max(x1, x) end
        end
    end
    return x0, x1
end

listener = PCSX.Events.createEventListener('GPU::Vsync', function()
    vsync = vsync + 1
    if step > #lengths then return end
    if vsync > 6000 then
        print('BOOT FAIL loading screen ' .. step .. ', ' .. wrong)
        step = #lengths + 1
        return
    end
    local shot = PCSX.GPU.takeScreenShot()
    local pixels = ffi.cast('uint16_t*', shot.data.data)
    -- The blue line says that a loading screen is up.
    if shot.width < 320 or bit.rshift(pixels[20 * shot.width + 100], 10) % 32 < 20 then
        if shown then step = step + 1 end
        shown = false
        if step > #lengths then print('BOOT OK: loading language') end
        return
    end
    if shown then return end
    local chars = lengths[step]
    local s0, s1 = ink(pixels, shot.width, 40)
    local c0, c1 = ink(pixels, shot.width, 60)
    local f0, f1 = ink(pixels, shot.width, 80)
    wrong = string.format('columns %d to %d, %d to %d, %d to %d', s0, s1, c0, c1, f0, f1)
    -- The system font's H stops short of its 8 pixels by up to 2 on each side.
    local function near(got, want) return math.abs(got - want) <= 2 end
    shown = near(s0, 40) and near(s1, 39 + 8 * chars) and near(c0, 140 - 4 * chars) and near(c1, 139 + 4 * chars)
        and f0 == 40 and f1 == 39 + 6 * chars
end)
