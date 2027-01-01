-- Looks at the shadows of tests/boot/fixture-shadowholes on the screen, run by pcsx-redux
-- with -dofile. The cards' texture has two holes, upper left and lower right. Light falls
-- through them where the texture has a palette; the 16 bpp card casts all of itself.
local ffi = require 'ffi'
-- The middle of each quarter: upper left, upper right, lower left, lower right.
local views = {
    {name = 'from above', {{156, 86}, {165, 86}, {156, 95}, {165, 95}}, {{156, 115}, {165, 115}, {156, 124}, {165, 124}},
     {{154, 143}, {166, 143}, {154, 153}, {166, 153}}},
    {name = 'from the side', {{154, 80}, {166, 80}, {154, 86}, {166, 86}}, {{152, 101}, {168, 101}, {152, 110}, {168, 110}},
     {{147, 135}, {176, 135}, {147, 155}, {176, 155}}},
}
local cards = {{'4 bpp', false, true, true, false}, {'8 bpp', false, true, true, false}, {'16 bpp', true, true, true, true}}
local vsync, stage, wrong = 0, 1, ''

local function matches()
    local shot = PCSX.GPU.takeScreenShot()
    local pixels = ffi.cast('uint16_t*', shot.data.data)
    for i, card in ipairs(cards) do
        for q, at in ipairs(views[stage][i]) do
            local red = bit.band(pixels[at[2] * shot.width + at[1]], 31)
            if (card[q + 1] and red > 4) or (not card[q + 1] and red < 26) then
                wrong = string.format('%s, quarter %d: red is %d at %d, %d', card[1], q, red, at[1], at[2])
                return false
            end
        end
    end
    return true
end

listener = PCSX.Events.createEventListener('GPU::Vsync', function()
    vsync = vsync + 1
    if stage > 2 or vsync % 10 ~= 0 then return end
    if matches() then
        stage = stage + 1
        if stage == 3 then print('BOOT OK: shadow holes') end
    elseif vsync > 1500 then
        print('BOOT FAIL shadow holes ' .. views[stage].name .. ', ' .. wrong)
        stage = 3
    end
end)
