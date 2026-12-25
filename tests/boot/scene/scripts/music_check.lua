-- XM songs (tests/boot/fixture-music, with nugget's demo song as SONG). The
-- first visit starts the song and loads the scene again; the second finds it
-- still playing, further on, asks for it again, then stops it. Passes with
-- "BOOT OK: music".
local frames, failed = 0, false
local visit = Persist.Get("visit") or 0

local function check(what, ok)
    if not ok and not failed then
        failed = true
        Debug.Log("BOOT FAIL music: " .. what)
    end
end

local function at()
    local order, row = Music.Position()
    return order and order * 256 + row
end

-- Rows between two readings close to each other; the song may have come round.
local function moved(from, to)
    return from and to and from ~= to
end

function onUpdate(self, dt)
    frames = frames + 1
    if visit == 0 then
        if frames == 1 then
            check("a song plays before any was asked for", not Music.IsPlaying() and at() == nil)
            check("a name no disc file can have was taken", not Music.Play("no such song"))
            check("Music.Play refused a name", Music.Play("song"))
        elseif frames == 10 then
            check("the song does not play", Music.IsPlaying() and Music.IsPlaying("SONG"))
            check("another song plays", not Music.IsPlaying("OTHER"))
            _G.from = at()
        elseif frames == 70 then
            check("the song stands still", moved(from, at()))
            Persist.Set("visit", 1)
            Persist.Set("at", at())
            Scene.Load(0)
        end
        return
    end
    if frames == 1 then
        check("the song stopped with the scene", Music.IsPlaying("song"))
        check("the song stood still through the load", moved(Persist.Get("at"), at()))
        Music.SetVolume(64)
        _G.from = at()
        Music.Play("song")
    elseif frames == 3 then
        check("asking again restarted the song", at() ~= 0 and at() >= from)
    elseif frames == 60 then
        check("the song stands still after the load", moved(from, at()))
        Music.Stop()
    elseif frames == 62 then
        check("Music.Stop left it playing", not Music.IsPlaying() and at() == nil)
        Music.Play("NOTHERE")
    elseif frames == 64 then
        check("a song that is not on the disc plays", not Music.IsPlaying())
        if not failed then Debug.Log("BOOT OK: music") end
    end
end
