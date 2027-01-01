-- Animation.GetFrame and SetFrame (tests/boot/fixture-animframe): `Ride` takes the lift 10 m
-- along X in 100 frames, with an event at frames 10, 50 and 80. Passes with "BOOT OK: animframe".
local n, failed, from, done = 0, false, 0, false
local lift

local function is(what, got, want)
    if got == want or failed then return end
    failed = true
    Debug.Log("BOOT FAIL animframe: update " .. n .. ": " .. what .. " is " .. tostring(got) .. ", not " .. tostring(want))
end
local function near(what, got, want, slack)
    if got < want - slack or got > want + slack then is(what, got, want) end
end
-- Where the lift is, in centimetres, which is ten times the frame.
local function x() return Entity.GetPosition(lift).x:raw() * 10000 / 4096 end
local function events() return RIDE_EVENTS[1] .. RIDE_EVENTS[2] .. RIDE_EVENTS[3] end

function onCreate(self) lift = Entity.Find("Lift") end

function onUpdate(self, dt)
    n = n + 1
    if failed or done then return end
    if n == 5 then
        is("the frame of an animation that does not play", Animation.GetFrame("Ride"), -1)
        Animation.SetFrame("Ride", 30)  -- nothing to move
        is("IsPlaying", Animation.IsPlaying("Ride"), false)
        Animation.Play("Ride", {onComplete = function() from = -1 end})
        is("the first frame", Animation.GetFrame("Ride"), 0)
        -- Past the first event, which does not fire, and to the one at 50, which does.
        Animation.SetFrame("Ride", 50)
        is("the frame", Animation.GetFrame("Ride"), 50)
        near("the lift at once", x(), 500, 3)
        Animation.Pause("Ride")
    elseif n == 20 then
        is("the frame, held", Animation.GetFrame("Ride"), 50)
        is("the events, held", events(), "000")
        Animation.SetFrame("Ride", 20)
        near("the lift, held and set", x(), 200, 3)
        Animation.SetFrame("Ride", 50)
        Animation.Resume("Ride")
    elseif n == 30 then
        local f = Animation.GetFrame("Ride")
        if f <= 50 or f >= 80 then is("the frame, ten updates on", f, "51 to 79") end
        near("the lift", x(), f * 10, 25)
        is("the events", events(), "010")
        Animation.SetFrame("Ride", 5000)
        is("the last frame", Animation.GetFrame("Ride"), 100)
        near("the lift at the end", x(), 1000, 3)
    elseif n > 30 and from == -1 then
        is("the events at the end", events(), "010")
        is("the frame after the end", Animation.GetFrame("Ride"), -1)
        done = true
        if not failed then Debug.Log("BOOT OK: animframe") end
    elseif n == 60 then
        is("onComplete", "not called", "called")
    end
end
