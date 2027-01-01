-- Reads g_inspect (src/scene/inspectblock.hh) out of the running engine's RAM as an
-- editor does, on tests/boot/fixture-agents, run by pcsx-redux with -dofile.
-- Passes once the names are there and Hound, which walks to Bone, has been
-- seen in two places.
local ffi = require 'ffi'
local vsync, base, low, high = 0, nil, nil, nil

local function find(ram)
    local at, n = nil, 0
    for i = 0, 0x200000 / 4 - 12 do
        if ram[i] == 0x53585350 and ram[i + 1] == 0x534e4950 and ram[i + 2] == 1 then at, n = i, n + 1 end
    end
    return n == 1 and at or nil, n
end

local function fail(why)
    print('BOOT FAIL inspect: ' .. why)
    base = false
end

listener = PCSX.Events.createEventListener('GPU::Vsync', function()
    vsync = vsync + 1
    if vsync < 300 or vsync % 30 ~= 0 or base == false then return end
    local bytes = PCSX.getMemPtr()
    local ram = ffi.cast('uint32_t*', bytes)
    if not base then
        local n
        base, n = find(ram)
        if not base then return fail(n .. ' blocks found') end
    end
    local function word(address) return ram[bit.band(address, 0x1fffff) / 4] end
    local function signed(address) return bit.tobit(word(address)) end
    local loads, objects, names, size = ram[base + 3], ram[base + 5], ram[base + 7], ram[base + 11]
    if objects == 0 then return end
    if loads ~= 1 or ram[base + 4] ~= 0 then return fail('scene ' .. ram[base + 4] .. ' load ' .. loads) end
    if names ~= objects or size ~= 92 then return fail(names .. ' names, ' .. objects .. ' objects of ' .. size) end
    local at = {}
    for i = 0, objects - 1 do
        local name = ffi.string(bytes + bit.band(word(ram[base + 8] + i * 4), 0x1fffff))
        at[name] = word(ram[base + 6] + i * 4)
    end
    if not at.Hound or not at.Bone then return fail('Hound or Bone is not in the table') end
    local x = signed(at.Hound + 4)
    -- It starts half way between its two points.
    low, high = math.min(low or x, x), math.max(high or x, x)
    if high - low > 64 then
        print(string.format('BOOT OK: inspect, %d objects', tonumber(objects)))
        base = false
    elseif vsync > 1500 then
        fail('Hound stays at ' .. x)
    end
end)
