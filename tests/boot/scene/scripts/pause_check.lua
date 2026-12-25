-- On Hound in pause.scene. A paused cutscene, animation or clip stands
-- still, fires no event and does not end; resumed, it goes on from there with
-- its onComplete and loop. Prints BOOT OK: pause.
local n, failed, bone, hound = 0, false, nil, nil
local events, done, held, bent = nil, "", nil, nil

local function check(ok, what)
    if not ok then
        failed = true
        Debug.Log("BOOT FAIL pause: " .. what)
    end
end
local function arm()
    local _, turn = SkinnedAnim.GetBone("Arm", 1)
    return turn.x._raw .. " " .. turn.y._raw .. " " .. turn.z._raw
end
local function where() return Entity.GetPosition(bone).x._raw .. " " .. Entity.GetPosition(hound).x._raw .. " " .. arm() end

function onUpdate(self, dt)
    n = n + 1
    if n == 1 then
        events = _G.PAUSE_EVENTS
        bone, hound = Entity.Find("Bone"), Entity.Find("Hound")
        Cutscene.Play("Show", { onComplete = function() done = done .. "c" end })
        Animation.Play("Lift", { loop = true, onComplete = function() done = done .. "l" end })
        Animation.Play("Other", { onComplete = function() done = done .. "o" end })
        SkinnedAnim.Play("Arm", "bend", { loop = true })
        check(not Cutscene.IsPaused() and not Animation.IsPaused("Lift") and not SkinnedAnim.IsPaused("Arm"), "paused at the start")
    elseif n == 12 then
        Cutscene.Pause()
        Animation.Pause("Lift")
        SkinnedAnim.Pause()
        held, bent = where(), arm()
    elseif n == 90 then
        check(where() == held, "moved while paused: " .. held .. " to " .. where())
        check(Cutscene.IsPaused() and Cutscene.IsPlaying(), "the cutscene: paused, still playing")
        check(Animation.IsPaused("Lift") and Animation.IsPlaying("Lift"), "the animation: paused, still playing")
        check(SkinnedAnim.IsPaused("Arm") and SkinnedAnim.IsPlaying("Arm"), "the clip: paused, still playing")
        check(events[1] == 0 and events[2] == 0, "events of what is paused")
        check(events[3] == 1 and done == "o", "the animation that was not paused: " .. events[3] .. " " .. done)
        Cutscene.Resume()
        Animation.Resume()
        SkinnedAnim.Resume("Arm")
    elseif n == 95 then
        check(where() ~= held and arm() ~= bent, "still after Resume")
    elseif n == 240 then
        check(events[1] == 1 and done == "oc", "the cutscene's event and onComplete: " .. events[1] .. " " .. done)
        check(events[2] >= 2 and Animation.IsPlaying("Lift"), "the animation lost its loop: " .. events[2])
        -- A new Play and a Stop both leave nothing paused.
        Animation.Pause()
        Animation.Stop("Lift")
        Animation.Play("Lift")
        check(not Animation.IsPaused("Lift"), "a new play is paused")
        Cutscene.Pause()
        Cutscene.Play("Show")
        check(not Cutscene.IsPaused() and done == "ocl", "a new cutscene is paused: " .. done)
        -- A clip played from the end of another keeps its own onComplete.
        SkinnedAnim.Play("Arm", "raise", { onComplete = function()
            SkinnedAnim.Play("Arm", "raise", { onComplete = function() done = done .. "s" end })
        end })
    elseif n == 400 then
        SkinnedAnim.Pause("Arm")
        check(done:sub(-1) == "s" and not SkinnedAnim.IsPaused("Arm"), "the clip after a clip: " .. done)
        -- A clip started by an event is not paused.
        SkinnedAnim.Play("Arm", "bend", { loop = true })
        SkinnedAnim.Pause("Arm")
        Cutscene.Play("Clip")
    elseif n == 430 then
        check(SkinnedAnim.GetClip("Arm") == "raise" and not SkinnedAnim.IsPaused("Arm"), "the clip of a cutscene's event")
        Animation.Play("Clip")
    elseif n == 460 then
        check(SkinnedAnim.GetClip("Arm") == "bend", "the clip of an animation's event")
        if not failed then Debug.Log("BOOT OK: pause") end
    end
end
