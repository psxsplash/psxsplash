-- On Hound in callbacks.scene. Every callback goes to the play it was given to,
-- a name that does not exist leaves the running cutscene alone, and an agent
-- that hears its target first still gets onTargetSeen when it comes into sight.
-- It then walks to where that was once.
-- Prints BOOT OK: callbacks.
local n, failed, hound, bone, home = 0, false, nil, nil, nil
local done, seen, lost, reached = "", 0, 0, 0

local function check(ok, what)
    if not ok then
        failed = true
        Debug.Log("BOOT FAIL callbacks: " .. what)
    end
end
local function near(fp, raw) return type(fp) == "table" and fp._raw > raw - 40 and fp._raw < raw + 40 end
local function note(letter) return function() done = done .. letter end end

function onTargetSeen(self) seen = seen + 1 end
function onTargetLost(self) lost = lost + 1 end
function onTargetReached(self) reached = reached + 1 end

function onUpdate(self, dt)
    n = n + 1
    if n == 1 then
        hound, bone = Actor.Find("Hound"), Actor.Find("Bone")
        home = Actor.GetPosition(bone)
        check(near(PSXMath.Sin(30), 2048) and near(PSXMath.Sin(-90), -4096), "Sin of whole degrees")
        check(near(PSXMath.Sin(FixedPoint.new(61) / 2), 2079) and near(PSXMath.Cos(FixedPoint.new(-60)), 2048), "Sin and Cos of a FixedPoint")
        -- Three plays of one animation: the third takes the first one's place.
        Animation.Play("Wait", { onComplete = note("a") })
        Cutscene.Play("Wait", { onComplete = note("x") })
        Cutscene.Play("Nothing", { onComplete = note("y"), loop = true })
        Animation.Play("Nothing", { onComplete = note("z") })
    elseif n == 10 then
        Animation.Play("Wait", { onComplete = note("b") })
    elseif n == 25 then
        check(done == "ax" or done == "xa", "the first callbacks: " .. done)
        done = ""
        Animation.Play("Wait", { onComplete = note("c") })
        check(not Cutscene.IsPlaying(), "the cutscene loops")
    elseif n == 60 then
        check(done == "bc", "callbacks of two plays at once: " .. done)
        -- An agent with neither sense, then one that only hears.
        check(Agent.GetLastKnownPos(hound) == nil, "a last known position before anything was sensed")
        Agent.SetState(hound, Agent.CUSTOM)
        Agent.SetAlertTimeout(hound, 2)
        Agent.SetHearingRange(hound, 15)
        Agent.SetTarget(hound, bone)
    elseif n == 90 then
        local p = Agent.GetLastKnownPos(hound)
        check(p ~= nil and p.x._raw == home.x._raw, "the position of what it heard")
        check(seen == 0 and lost == 0, "hearing alone: seen " .. seen .. ", lost " .. lost)
        Agent.SetVisionAngle(hound, 180)
        Agent.SetVisionRange(hound, 15)
    elseif n == 120 then
        check(seen == 1 and lost == 0, "in sight: seen " .. seen .. ", lost " .. lost)
        Actor.SetPosition(bone, Vec3.new(200, home.y, 200))
    elseif n == 150 then
        check(seen == 1 and lost == 1, "gone: seen " .. seen .. ", lost " .. lost)
        Actor.SetPosition(bone, home)
    elseif n == 180 then
        check(seen == 2 and lost == 1, "back: seen " .. seen .. ", lost " .. lost)
        Actor.SetPosition(bone, Vec3.new(200, home.y, 200))
    elseif n == 210 then
        reached = 0
        -- Arrived, it would go on to the player, whom it senses from anywhere here.
        Agent.SetVisionRange(hound, 0)
        Agent.SetHearingRange(hound, 0)
        Agent.SetState(hound, Agent.INVESTIGATE)
    elseif n == 420 then
        check(reached == 1, "walked to where it was: arrived " .. reached .. " times")
        if not failed then Debug.Log("BOOT OK: callbacks") end
    end
end
