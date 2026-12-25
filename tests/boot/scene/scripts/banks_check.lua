-- Sample banks: tests/boot/boot.sh passes on "BOOT OK: banks". `pre` is on the
-- scene's preload list, `swap` is loaded here (tests/boot/mkbanks.py).
local frames = 0
local failed = false
local old = nil
local songAt = nil

local function position()
    local order, row = Music.Position()
    return order and order * 256 + row
end

local function check(ok, what)
    if not ok then
        failed = true
        Debug.Log("BOOT FAIL: " .. what)
    end
end

function onUpdate(self, dt)
    frames = frames + 1
    if frames == 1 then
        check(Audio.IsBankLoaded("pre"), "pre is preloaded")
        check(not Audio.IsBankLoaded("swap"), "swap is not loaded yet")
        check(Audio.Play("swap/tone") == -1, "a clip of a bank not loaded plays nothing")
        check(Audio.Find("tone", "swap") == nil, "nor is it found")
        check(not Audio.LoadBank("missing"), "a bank not on the disc is refused")
        check(not Audio.LoadBank("bad/name"), "a bad name is refused")
    elseif frames == 2 then
        check(Audio.LoadBank("swap"), "swap loads")
        old = Audio.Find("tone", "swap")
        check(old ~= nil, "swap/tone is found")
        local v = Audio.Play(old)
        check(v >= 0, "swap/tone plays")
        Debug.Log("BANKS: swap/tone on voice " .. tostring(v))
    elseif frames == 60 then
        check(Audio.UnloadBank("swap"), "swap unloads")
        check(not Audio.IsBankLoaded("swap"), "swap is gone")
        check(Audio.Play(old) == -1, "a handle of an unloaded bank plays nothing")
        check(Audio.Play("swap/tone") == -1, "nor does its name")
        check(not Audio.UnloadBank("swap"), "unloading twice is refused")
        Debug.Log("BANKS: swap unloaded")
    elseif frames == 90 then
        local v = Audio.Play("pre/tone")
        check(v >= 0, "pre/tone plays")
        check(Audio.Find("tone") == Audio.Find("tone", "pre"), "a bare clip name is found in the loaded banks")
        Debug.Log("BANKS: pre/tone on voice " .. tostring(v))
    elseif frames == 180 then
        check(Audio.LoadBank("Swap"), "swap loads again, by any case")
        local new = Audio.Find("tone", "swap")
        check(new ~= nil and new ~= old, "a new handle")
        check(Audio.Play(old) == -1, "the old handle still plays nothing")
        local v = Audio.Play(new)
        check(v >= 0, "swap/tone plays again")
        Debug.Log("BANKS: swap/tone again on voice " .. tostring(v))
    elseif frames == 280 then
        -- With a place in the scene, by handle and by name.
        local v = Audio.PlayAt("swap/tone", self.position, { far = 1000, volume = 100 })
        check(v >= 0, "swap/tone plays from a place")
        check(Audio.PlayAt(old, self.position, { far = 1000 }) == -1, "an old handle plays from no place")
        check(Music.Play("song"), "a song is asked for")
    elseif frames == 300 then
        -- A song (fixture-music's) beside the banks.
        check(Music.IsPlaying("song"), "the song plays")
        check(Audio.UnloadBank("swap"), "swap unloads under the song")
        check(Audio.LoadBank("swap"), "and loads again")
        check(Audio.Play("swap/tone") >= 0, "swap/tone plays beside the song")
        songAt = position()
    elseif frames == 340 then
        check(Music.IsPlaying("song") and position() ~= songAt, "the song goes on")
        if not failed then Debug.Log("BOOT OK: banks") end
    end
end
