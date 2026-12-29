-- Measures the texts of tests/boot/fixture-textalign on the screen, run by
-- pcsx-redux with -dofile: the first and last column with ink of each, before
-- and after its script makes them longer.
local ffi = require 'ffi'
-- y of each text and its first and last column, for the short and the long text.
-- The glyphs of the custom font fill their width; the system font's H stops short
-- of its 8 pixels by up to 2 on each side.
local texts = {
    {name = 'system left', y = 20, slack = 2, {40, 55}, {40, 79}},
    {name = 'system centre', y = 40, slack = 2, {132, 147}, {120, 159}},
    {name = 'system right', y = 60, slack = 2, {224, 239}, {200, 239}},
    {name = 'left', y = 90, slack = 0, {40, 60}, {40, 100}},
    {name = 'centre', y = 110, slack = 0, {129, 149}, {109, 169}},
    {name = 'right', y = 130, slack = 0, {219, 239}, {179, 239}},
    {name = 'stretched', y = 150, slack = 0, {139, 159}, {119, 179}},
    {name = 'off the left edge', y = 170, slack = 0, {29, 49}, {9, 69}},
}
local vsync, stage, wrong = 0, 1, ''

local function matches()
    local shot = PCSX.GPU.takeScreenShot()
    local pixels = ffi.cast('uint16_t*', shot.data.data)
    for _, t in ipairs(texts) do
        local x0, x1 = 999, -1
        for y = t.y, t.y + 7 do
            for x = 0, shot.width - 1 do
                if bit.band(pixels[y * shot.width + x], 31) > 20 then x0, x1 = math.min(x0, x), math.max(x1, x) end
            end
        end
        local a, b = t[stage][1], t[stage][2]
        if x0 < a or x0 > a + t.slack or x1 > b or x1 < b - t.slack then
            wrong = string.format('%s: columns %d to %d, not %d to %d', t.name, x0, x1, a, b)
            return false
        end
    end
    return true
end

listener = PCSX.Events.createEventListener('GPU::Vsync', function()
    vsync = vsync + 1
    if stage > 2 or vsync % 10 ~= 0 then return end
    if matches() then
        stage = stage + 1
        if stage == 3 then print('BOOT OK: text alignment') end
    elseif vsync > 1500 then
        print('BOOT FAIL text alignment, text ' .. stage .. ', ' .. wrong)
        stage = 3
    end
end)
