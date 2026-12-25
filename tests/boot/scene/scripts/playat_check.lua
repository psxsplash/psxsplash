-- Sounds with a place in the scene (tests/boot/fixture-playat). tests/boot/playat.lua
-- watches the voices' volume registers from the outside: after each step the volume of
-- voice 23, a silent tone, is set to the step's number, and it checks what the other
-- voices were given. What a script can see is checked here.
local MARKER = 23
local v = {}  -- the voices, by name
local crate, crate2, rock
local failed = false  -- ends the test

local function m(metres) return FixedPoint.new(metres) / 100 end
local function at(x, y, z) return Vec3.new(m(x), m(y), m(z)) end
local function cm(centimetres) return FixedPoint.new(centimetres) / 10000 end
local function options(t)
    t.near, t.far = m(2), m(12)
    return t
end
local function check(what, ok)
    if ok then return end
    failed = true
    Debug.Log("BOOT FAIL playat: " .. what)
end
-- Tells which half of the screen a place shows up in: 101 right, 102 left.
local side
local function lookAt(p)
    local x, _, visible = PSXMath.Convert3DTo2D(p)
    check("the sound is behind the camera", visible)
    side = x > 160 and 101 or 102
end

local function voice(name, ch)
    check(name .. " got voice " .. tostring(ch), ch ~= nil and ch >= 0 and ch ~= MARKER)
    v[name] = ch
    return ch
end

-- Runs f with all voices free but the marker's: a few frames on, once they are.
local pending
local settle = 0
local function fresh(f)
    for ch = 0, MARKER - 1 do Audio.Stop(ch) end
    pending, settle = f, 5
    return 10
end
local late  -- called when the crate gets where it walks: the last scripts of a frame
local homeY
local playerAt

-- One a frame. A number returned is that many frames to wait before the marker.
local steps = {
    -- 1 to 4: near to far
    function() voice("a", Audio.PlayAt("tone", at(0, 0, 1), options{ volume = 128 })) end,
    function() Audio.Attach(v.a, at(0, 0, 7)) end,
    function() Audio.Attach(v.a, at(0, 0, 11)) end,
    function() Audio.Attach(v.a, at(0, 0, 13)) return 30 end,
    -- 5 to 9: around the camera
    function() Audio.Attach(v.a, at(5, 0, 0)) end,
    function() Audio.Attach(v.a, at(-5, 0, 0)) end,
    function() Audio.Attach(v.a, at(4, 0, 4)) lookAt(at(4, 0, 4)) end,
    function() Audio.Attach(v.a, at(1, 0, 0)) end,
    function() Audio.Attach(v.a, at(0, 0, 0)) end,
    -- 10, 11: the camera turns to one side, then the other
    function()
        Camera.SetRotation(Vec3.new(0, FixedPoint.new(1) / 4, 0))
        Audio.Attach(v.a, at(0, 0, 5))
        lookAt(at(0, 0, 5))
    end,
    function()
        Camera.SetRotation(Vec3.new(0, FixedPoint.new(-1) / 4, 0))
        lookAt(at(0, 0, 5))
    end,
    -- 12: the camera walks away
    function()
        Camera.SetRotation(Vec3.new(0, 0, 0))
        Camera.SetPosition(at(0, 0, -4))
    end,
    -- 13, 14: options
    function()
        Camera.SetPosition(at(0, 0, 0))
        voice("squared", Audio.PlayAt("tone", at(0, 0, 7), options{ volume = 128, falloff = "squared" }))
    end,
    function() voice("middle", Audio.PlayAt("tone", at(5, 0, 0), options{ volume = 128, pan = false })) end,
    -- 15: a short sound out of earshot takes no voice
    function() check("a short sound out of earshot plays", Audio.PlayAt("blip", at(0, 0, 13), options{}) == -1) end,
    -- 16, 17: one within earshot, and its end
    function() voice("blip", Audio.PlayAt("blip", at(0, 0, 1), options{ volume = 128 })) end,
    function() return 60 end,
    -- 18: the voice it had goes to a plain sound
    function() check("the ended sound's voice is not free", Audio.Play("tone", 128, 0) == v.blip) return 3 end,
    -- 19, 20: a loop out of earshot plays on in silence
    function() Audio.Stop(v.blip) voice("loop", Audio.PlayAt("tone", at(0, 0, 13), options{ volume = 128 })) return 60 end,
    function() Audio.Attach(v.loop, at(0, 0, 1)) end,
    -- 21, 22: Audio.SetVolume is the loudest it gets
    function() Audio.Attach(v.loop, at(0, 0, 7)) Audio.SetVolume(v.loop, 64) end,
    function() Audio.Attach(v.loop, at(0, 0, 1)) end,
    -- 23 to 25: on its own, then back
    function() Audio.Detach(v.loop) Camera.SetPosition(at(0, 0, -20)) end,
    function() Audio.SetVolume(v.loop, 96, 127) Camera.SetPosition(at(0, 0, 0)) end,
    function() Audio.Attach(v.loop, at(0, 0, 7)) end,
    -- 26, 27: two objects with one clip
    function()
        return fresh(function()
            Entity.SetPosition(crate, at(0, 0, 1))
            Entity.SetPosition(crate2, at(5, 0, 0))
            voice("one", Audio.PlayAt("tone", crate, options{ volume = 128 }))
            voice("two", Audio.PlayAt("tone", crate2, options{ volume = 128 }))
        end)
    end,
    function() Entity.SetPosition(crate, at(0, 0, 7)) Entity.SetPosition(crate2, at(-5, 0, 0)) end,
    -- 28: back in its pool and out again somewhere else, in one go
    function()
        rock = Scene.Spawn("crates", m(0), m(0), m(1))
        voice("rock", Audio.PlayAt("tone", rock, options{ volume = 128 }))
        Scene.Despawn(rock)
        check("not the same copy", Scene.Spawn("crates", m(0), m(0), m(11)) == rock)
    end,
    -- 29: switched off, then moved
    function()
        Audio.Attach(v.rock, rock)
        Entity.SetPosition(rock, at(0, 0, 7))
        Entity.SetActive(rock, false)
        Entity.SetPosition(rock, at(0, 0, 1))
    end,
    -- 30: the same without Scene.Despawn or Entity.SetActive, 31: a handle of Actor.Find
    function()
        rock = Scene.Spawn("crates", m(0), m(0), m(1))
        Audio.Attach(v.rock, rock)
        rock.active = false
        check("not the same copy", Scene.Spawn("crates", m(0), m(0), m(11)) == rock)
    end,
    function() Audio.Attach(v.rock, Actor.Find("Crate (3)")) end,
    -- 32: another sound on a voice that had a place
    function()
        Audio.Stop(v.rock)
        check("the voice is not free", Audio.Play("tone", 128, 0) == v.rock)
        return 3
    end,
    -- 33: not a place, not a placed sound
    function()
        check("a sound at no place plays", Audio.PlayAt("tone", nil) == -1 and Audio.PlayAt("tone", {}) == -1 and
            Audio.PlayAt("nope", at(0, 0, 0)) == -1)
        Audio.Attach(v.rock, at(0, 0, 1))
        Audio.Attach(-1, at(0, 0, 1))
        Audio.Detach(99)
    end,
    -- 34, 35: one distance given, past the default of the other
    function()
        return fresh(function()
            voice("a", Audio.PlayAt("tone", Vec3.new(0, 0, cm(50)), { far = m(1), volume = 128 }))
        end)
    end,
    function() voice("b", Audio.PlayAt("tone", at(0, 0, 40), { near = m(20), volume = 128 })) end,
    -- 36: close to the camera the sides fade out without a near distance too
    function() voice("c", Audio.PlayAt("tone", Vec3.new(cm(25), 0, 0), { near = 0, far = m(12), volume = 128 })) end,
    -- 37, 38: the player
    function()
        playerAt = Player.GetPosition()
        Camera.SetPosition(Vec3.new(playerAt.x, playerAt.y, playerAt.z - m(7)))
        voice("player", Audio.PlayAt("tone", Actor.GetPlayer(), options{ volume = 128 }))
    end,
    function() Player.SetPosition(Vec3.new(playerAt.x - m(2), playerAt.y, playerAt.z)) end,
    -- 39: off, moved and on again in one go
    function()
        return fresh(function()
            Camera.SetPosition(at(0, 0, 0))
            Entity.SetPosition(rock, at(0, 0, 1))
            voice("rock", Audio.PlayAt("tone", rock, options{ volume = 128 }))
            rock.active = false
            Entity.SetPosition(rock, at(0, 0, 11))
            rock.active = true
        end)
    end,
    -- 40: off when the sound starts, on again and moved later
    function()
        Entity.SetPosition(rock, at(0, 0, 1))
        rock.active = false
        voice("rock", Audio.PlayAt("tone", rock, options{ volume = 128 }))
        rock.active = true
        Entity.SetPosition(rock, at(0, 0, 11))
        return 10
    end,
    -- 41, 42: the voice of a sound that ended on its own goes to a plain one
    function() voice("blip", Audio.PlayAt("blip", at(0, 0, 1), options{})) Audio.Detach(v.blip) return 60 end,
    function()
        check("the ended sound's voice is not free", Audio.Play("tone", 128, 0) == v.blip)
        Audio.Attach(v.blip, at(0, 0, 1))
        return 3
    end,
    -- 43: a stopped sound has no place
    function() Audio.Stop(v.rock) Audio.SetVolume(v.rock, 128, 0) end,
    -- 44, 45: a sound that starts just before the volumes are worked out
    function()
        fresh(function()
            local playAt, tone, from, how = Audio.PlayAt, Audio.Find("tone"), at(0, 0, 1), options{ volume = 128 }
            late = function() late = nil v.late = playAt(tone, from, how) end
            -- On the open floor, where the player started.
            Entity.SetPosition(crate, Vec3.new(playerAt.x, homeY, playerAt.z))
            Agent.MoveTo(Actor.Find("Crate"), Vec3.new(playerAt.x - m(1), homeY, playerAt.z))
        end)
        return 240
    end,
    function() check("the crate walks on", late == nil) voice("late", v.late) Audio.Attach(v.late, at(0, 0, 7)) end,
    -- 46, 47: a song takes voices 0 to 4 from placed sounds
    function()
        fresh(function()
            Entity.SetPosition(crate, at(5, 0, 0))
            for i = 1, 23 do voice("s", Audio.PlayAt("tone", crate, options{ volume = 128 })) end
            Music.Play("song")
        end)
        return 40
    end,
    function() check("no song", Music.IsPlaying("song")) Entity.SetPosition(crate, at(-5, 0, 0)) end,
    -- 48: a clip with distances of its own, 4 m and 20 m, 49: the call's win over them
    function() return fresh(function() voice("own", Audio.PlayAt("own", at(0, 0, 12), { volume = 128 })) end) end,
    function() voice("given", Audio.PlayAt("own", at(0, 0, 7), options{ volume = 128 })) end,
    -- 50, 51: one given, the other is the clip's
    function() voice("far", Audio.PlayAt("own", at(0, 0, 8), { far = m(12), volume = 128 })) end,
    function() voice("near", Audio.PlayAt("own", at(0, 0, 15), { near = m(10), volume = 128 })) end,
    -- 52, 53: one given, past the clip's other one
    function() voice("far", Audio.PlayAt("own", Vec3.new(0, 0, cm(175)), { far = m(3), volume = 128 })) end,
    function() voice("near", Audio.PlayAt("own", at(0, 0, 105), { near = m(30), volume = 128 })) end,
    -- 54: a clip without its own
    function() voice("none", Audio.PlayAt("tone", at(0, 0, 7), { volume = 128 })) end,
}

local step, wait, frames = 0, 0, 0

function onTargetReached(self)
    if late then late() end
end

function onUpdate(self, dt)
    frames = frames + 1
    if frames < 10 or failed then return end
    if step == 0 then
        crate, crate2 = Entity.Find("Crate"), Entity.Find("Crate (3)")
        homeY = Entity.GetPosition(crate).y
        Camera.FollowPsxPlayer(false)
        Camera.SetPosition(at(0, 0, 0))
        Camera.SetRotation(Vec3.new(0, 0, 0))
        check("the marker's voice is taken", Audio.Play("tone", 0) == MARKER)
    elseif wait > 0 then
        settle = settle - 1
        if pending and settle == 0 then
            local f = pending
            pending = nil
            f()
        end
        wait = wait - 1
        return
    elseif steps[step] then
        if side then Audio.SetVolume(MARKER, side) end
        side = nil
        Audio.SetVolume(MARKER, step)
    end
    step = step + 1
    if steps[step] then wait = steps[step]() or 0 end
end
