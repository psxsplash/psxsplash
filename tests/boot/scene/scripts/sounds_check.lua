-- Many sounds started in one go (tests/boot/fixture-sounds, one looping tone).
-- Each Audio.Play must get a voice of its own, and each voice must start: with
-- all 24 sounding, one more finds no voice. Then the same beside a song, on the
-- voices it leaves. A sound started right after the one before it on that voice was
-- stopped must play on past its end when it loops, and end when it does not. Passes
-- with "BOOT OK: sounds".
local SONG_VOICES = 5  -- nugget's demo song
local LONGER = 16  -- updates, 1.5 times the clip at 60 a second
local ROUNDS = 40
local frames, failed = 0, false

local function check(what, ok)
    if not ok then
        failed = true
        Debug.Log("BOOT FAIL sounds: " .. what)
    end
end

local function distinct(what, voices)
    local seen = {}
    for i = 1, #voices do
        local v = voices[i]
        check(what .. ": sound " .. i .. " got voice " .. v, v >= 0 and v < 24 and not seen[v])
        seen[v] = true
    end
end

-- Stops, waits a little and starts a clip: a stopped voice is free at once.
local function restart(stop, ch, wait, name)
    local play, clip = Audio.Play, Audio.Find(name)
    stop(ch)
    for i = 1, wait do end
    return play(clip)
end

-- Puts a loop on every free voice, and returns how many there were.
local function fill()
    local n = 0
    while n < 25 and Audio.Play("tone") >= 0 do n = n + 1 end
    return n
end

-- With all voices from first up taken: stops each and starts it again, a little later every time.
local function restarts(first)
    for ch = first, 23 do
        local v = restart(Audio.Stop, ch, ch - first, "tone")
        check("voice " .. v .. " in place of " .. ch, v == ch)
    end
end

function onUpdate(self, dt)
    frames = frames + 1
    if frames == 10 then
        distinct("two in one line", {Audio.Play("tone"), Audio.Play("tone")})
        Audio.StopAll()
    elseif frames == 20 then
        local tone, play, voices = Audio.Find("tone"), Audio.Play, {}
        for i = 1, 24 do voices[i] = play(tone) end
        distinct("24 in a loop", voices)
    elseif frames == 30 then
        check("a voice is free under 24 sounds", Audio.Play("tone") < 0)
        Audio.StopAll()
    elseif frames == 40 then
        check("no voice after Audio.StopAll", Audio.Play("tone") >= 0)
        Audio.StopAll()
        Music.Play("song")
    elseif frames == 60 then
        check("the song does not play", Music.IsPlaying("song"))
        local voices = {}
        repeat
            voices[#voices + 1] = Audio.Play("tone")
        until voices[#voices] < 0 or #voices > 24
        voices[#voices] = nil
        distinct("beside a song", voices)
        _G.beside = #voices
    elseif frames == 70 then
        check(_G.beside .. " sounds beside a song", _G.beside == 24 - SONG_VOICES)
        check("a voice is free under a song and its sounds", Audio.Play("tone") < 0)
        restarts(SONG_VOICES)
    elseif frames == 70 + LONGER then
        check("a sound started again beside a song ended", fill() == 0)
        Music.Stop()
    elseif frames == 100 then
        Audio.StopAll()
        fill()
    elseif frames == 110 then
        fill()
        restarts(0)
    elseif frames == 110 + LONGER then
        check("a sound started again ended", fill() == 0)
    elseif frames >= 130 and frames < 130 + ROUNDS * 20 then
        local round, at = (frames - 130) / 20, (frames - 130) % 20
        if at == 0 then
            local v = restart(Audio.StopAll, nil, (round - round % 2) / 2, round % 4 == 3 and "blip" or "tone")
            check("round " .. round .. ": no voice", v >= 0)
        elseif at == LONGER then
            -- A loop still has its voice, the short sound does not.
            local free = fill()
            check("round " .. round .. ": " .. free .. " voices free", free == (round % 4 == 3 and 24 or 23))
        end
    elseif frames == 130 + ROUNDS * 20 then
        fill()
    elseif frames == 140 + ROUNDS * 20 then
        local tone, play, voices = Audio.Find("tone"), Audio.Play, {}
        Audio.StopAll()
        for i = 1, 100 do end
        for i = 1, 24 do voices[i] = play(tone) end
        distinct("24 after 24", voices)
    elseif frames == 140 + ROUNDS * 20 + LONGER then
        check("one of 24 after 24 ended", fill() == 0)
    elseif frames > 160 + ROUNDS * 20 and frames <= 180 + ROUNDS * 20 then
        -- The voice plays a silent block of 28 samples for a start: all through it.
        local lost = 0
        for i = 1, 20 do
            if restart(Audio.Stop, 23, i * 10, "tone") ~= 23 then lost = lost + 1 end
        end
        check(lost .. " of 20 found no voice after Audio.Stop", lost == 0)
    elseif frames == 180 + ROUNDS * 20 + LONGER then
        check("one of 24 ended after many stops", fill() == 0)
        if not failed then Debug.Log("BOOT OK: sounds") end
    end
end
