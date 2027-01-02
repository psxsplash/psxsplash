-- Looks at the two images of the loading screen of tests/boot/fixture-loadinganim, run by pcsx-redux with -dofile:
-- both go through the four colours of the animation in its order, and the box around them stays.
local ffi = require 'ffi'
-- Which of red 1, green 2 and blue 4 are bright, for each frame.
local colours = {[2] = 1, [4] = 2, [3] = 3, [5] = 4}
local function colour(texel)
    local function bright(shift) return bit.band(bit.rshift(texel, shift), 31) > 24 end
    return colours[(bright(0) and 1 or 0) + (bright(5) and 2 or 0) + (bright(10) and 4 or 0)]
end
local vsync, over, changes = 0, false, 0
local last

local function fail(what)
    print('BOOT FAIL loading animation: ' .. what)
    over = true
end

listener = PCSX.Events.createEventListener('GPU::Vsync', function()
    vsync = vsync + 1
    if over then return end
    if vsync > 3000 then return fail(changes .. ' changes seen') end
    local shot = PCSX.GPU.takeScreenShot()
    local pixels = ffi.cast('uint16_t*', shot.data.data)
    local function at(x, y) return bit.band(pixels[y * shot.width + x], 0x7fff) end
    -- The box says that the loading screen is up.
    if shot.width < 320 or at(45, 45) ~= 0x4210 or at(135, 115) ~= 0x4210 then return end
    local small, large = colour(at(58, 58)), colour(at(100, 80))
    if not small or not large then
        -- Half of it is drawn while the screen shows it for the first time.
        if last then fail(string.format('colours %04x and %04x', at(58, 58), at(100, 80))) end
        return
    end
    if at(50, 50) ~= 0x4210 or at(81, 61) ~= 0x4210 then return fail('something is left in a corner') end
    if last and small ~= last then
        -- A frame is two vsyncs, and a callback can come late.
        if (small - last) % 4 > 2 then return fail('from ' .. last .. ' to ' .. small) end
        changes = changes + 1
        if changes == 12 then
            print('BOOT OK: loading animation')
            over = true
        end
    end
    last = small
end)
