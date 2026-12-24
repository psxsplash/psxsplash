-- Many sounds started in one go (tests/boot/fixture-sounds, one looping tone).
-- Each Audio.Play must get a voice of its own, and each voice must start: with
-- all 24 sounding, one more finds no voice. Then the same beside a song, on the
-- voices it leaves. Passes with "BOOT OK: sounds".
local SONG_VOICES = 5  -- nugget's demo song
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
        if not failed then Debug.Log("BOOT OK: sounds") end
    end
end
