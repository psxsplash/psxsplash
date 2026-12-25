-- Looks at the screen of tests/boot/fixture-compact, run by pcsx-redux with
-- -dofile: a wall of compact meshes that is red, then blue. Passes when the
-- blue wall covers the pixels the red one did, with no hole in either.
local ffi = require 'ffi'
local vsync, red, done = 0, 0, false

-- Pixels of each colour, and the ones of other colours inside the box they fill.
local function look()
    local shot = PCSX.GPU.takeScreenShot()
    local w, h = shot.width, shot.height
    local pixels = ffi.cast('uint16_t*', shot.data.data)
    local reds, blues, x0, y0, x1, y1 = 0, 0, w, h, -1, -1
    for y = 0, h - 1 do
        for x = 0, w - 1 do
            local p = pixels[y * w + x]
            local r, g, b = bit.band(p, 31), bit.band(bit.rshift(p, 5), 31), bit.band(bit.rshift(p, 10), 31)
            local isred, isblue = r > 12 and g < 4 and b < 4, b > 12 and r < 4 and g < 4
            if isred then reds = reds + 1 end
            if isblue then blues = blues + 1 end
            if isred or isblue then
                x0, y0, x1, y1 = math.min(x0, x), math.min(y0, y), math.max(x1, x), math.max(y1, y)
            end
        end
    end
    return reds, blues, (x1 - x0 + 1) * (y1 - y0 + 1) - reds - blues
end

listener = PCSX.Events.createEventListener('GPU::Vsync', function()
    vsync = vsync + 1
    if done or vsync < 300 or vsync % 10 ~= 0 then return end
    local reds, blues, holes = look()
    if blues == 0 and holes == 0 and reds > 10000 then red = reds end
    if red > 0 and blues == red and reds == 0 and holes == 0 then
        print('BOOT OK: compact, ' .. blues .. ' pixels')
        done = true
    elseif vsync > 2400 then
        print('BOOT FAIL compact: red ' .. red .. ', now ' .. reds .. ' red, ' .. blues .. ' blue, ' .. holes .. ' holes')
        done = true
    end
end)
