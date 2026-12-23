-- Hit boxes and the walkable area (tests/boot/fixture-collisions). The Shot (a
-- sphere) is in group B and hits A and the player, the Enemy (a cylinder) is in A
-- and hits B, the Decoy stands in the Enemy in groups nobody hits, the Crate is in
-- A and has no script and the Ball has no hit box. collisions_log.lua logs their
-- events in _G.HITS. Passes with "BOOT OK: collisions".
local frames, failed = 0, false
local shot, enemy, decoy, crate, ball
_G.HITS = ""

local function check(what, got, want)
    got, want = tostring(got), tostring(want)
    if got ~= want and not failed then
        failed = true
        Debug.Log("BOOT FAIL collisions: " .. what .. " is " .. got .. ", not " .. want)
    end
end

-- The events since the last step.
local function events(step, want)
    check(step .. " events", _G.HITS, want)
    _G.HITS = ""
end

local G = CollisionGroup
local home

local steps = {
    function(self)
        shot, enemy, decoy = Entity.Find("Shot"), Entity.Find("Enemy"), Entity.Find("Decoy")
        crate, ball = Entity.Find("Crate"), Entity.Find("Ball")
        events(1, "")
        check("1 GetGroups", Collision.GetGroups(enemy), G.A)
        check("1 GetHits", Collision.GetHits(shot), G.A + G.Player)
        check("1 GetGroups without a hit box", Collision.GetGroups(ball), 0)
        check("1 GetGroups of nil", Collision.GetGroups(nil), 0)
        check("1 InGroup", Collision.InGroup(shot, G.B + G.C), true)
        check("1 InGroup of another", Collision.InGroup(shot, G.A), false)
        check("1 IsTouching", Collision.IsTouching(shot, enemy), false)
        home = Entity.GetPosition(shot)
        Entity.SetPosition(shot, Entity.GetPosition(enemy))
    end,
    function(self)
        events(2, "+Shot>Enemy +Enemy>Shot ")
        check("2 IsTouching", Collision.IsTouching(shot, enemy), true)
        check("2 IsTouching the other way", Collision.IsTouching(enemy, shot), true)
        check("2 IsTouching the decoy", Collision.IsTouching(enemy, decoy), false)
        -- Gone and back before the next check, as a pool hands out a shot again.
        Entity.SetActive(shot, false)
        Entity.SetActive(shot, true)
    end,
    function(self)
        events(3, "-Enemy>Shot +Shot>Enemy +Enemy>Shot ")
        Collision.SetGroups(enemy, 0)
    end,
    function(self)
        events(4, "+Enemy>Shot ")
        Collision.SetHits(enemy, 0)
        check("4 IsTouching", Collision.IsTouching(shot, enemy), false)
    end,
    function(self)
        events(5, "")
        Collision.SetGroups(enemy, G.A)
    end,
    function(self)
        events(6, "+Shot>Enemy ")
        Entity.SetPosition(shot, Player.GetPosition())
    end,
    function(self)
        events(7, "-Shot>Enemy pShot ")
        Entity.SetPosition(shot, Entity.GetPosition(crate))
        home = Entity.GetPosition(ball)
        Entity.SetPosition(ball, Vec3.new(50, home.y, 50))
    end,
    function(self)
        events(8, "+Shot>Crate wBall ")
        Entity.SetActive(crate, false)
        Entity.SetPosition(ball, home)
    end,
    function(self)
        events(9, "-Shot>Crate ")
        -- Turned off inside, back on outside: it left nothing.
        Entity.SetActive(ball, false)
        Entity.SetPosition(ball, Vec3.new(50, home.y, 50))
        Entity.SetActive(ball, true)
        -- Two targets on one spot, and a shot that turns itself off.
        _G.ONE_HIT = true
        Collision.SetHits(enemy, G.B)
        Entity.SetPosition(crate, Entity.GetPosition(enemy))
        Entity.SetActive(crate, true)
        Entity.SetPosition(shot, Entity.GetPosition(enemy))
    end,
    function(self)
        events(10, "+Shot>Enemy +Enemy>Shot -Enemy>Shot ")
        if not failed then Debug.Log("BOOT OK: collisions") end
    end,
}

function onUpdate(self, dt)
    frames = frames + 1
    if failed or frames % 10 ~= 0 then return end
    local step = steps[frames / 10]
    if step then step(self) end
end
