-- Full heap check (tests/boot/fixture-memfull): fills the heap with strings
-- until nothing fits, then runs nested string.gsub calls, the engine's largest
-- stack frames. The heap must stop short of the stack: an allocation fails with
-- an error the script can catch, and every string still holds what was written.
-- Passes with "BOOT OK: memory full".
local frames = 0

local function nest(depth)
    if depth == 0 then return "y" end
    return (string.gsub("x", "x", function() return nest(depth - 1) end))
end

function onUpdate(self, dt)
    frames = frames + 1
    if frames ~= 30 then return end
    local held, bytes = {}, 0
    for i = 1, 512 do held[i] = false end  -- the table itself must not grow later
    local n, size = 0, 8192
    while size >= 64 and n < 512 do
        local ok, s = pcall(string.rep, "z", size)
        if ok then
            n = n + 1
            held[n] = s
            bytes = bytes + size
        else
            size = size / 2
        end
    end
    -- A little room for the calls below.
    held[1] = false
    held[2] = false
    collectgarbage()
    local ok, deep = pcall(nest, 4)
    local bad = 0
    for i = 3, n do
        local s = held[i]
        if string.byte(s, 1) ~= 122 or string.byte(s, #s) ~= 122 or string.find(s, "[^z]") then bad = bad + 1 end
    end
    held = nil
    collectgarbage()
    Debug.Log("memory full: " .. bytes .. " bytes in " .. n .. " strings, nested " .. tostring(ok) .. " " .. tostring(deep) .. ", damaged " .. bad)
    if bytes > 0 and n < 512 and ok and deep == "y" and bad == 0 then Debug.Log("BOOT OK: memory full")
    else Debug.Log("BOOT FAIL: memory full") end
end
