-- Track axes check (tests/boot/fixture-axes): object position tracks that leave
-- axes alone, and keys that are offsets from the start. "lift" drives only Y of
-- Crate (2) while the script moves its X; "step" moves Crate (3) by 1 along X
-- from wherever it is, so playing it twice moves it twice; "pan" moves the
-- camera by 2 along Z and leaves its X and Y. Passes with "BOOT OK: track axes".
local frames, a, b, x0, bx, cam = 0, nil, nil, nil, nil, nil
local camEnd, steps, failed = nil, 0, nil

-- Lua positions are in units of the scene's GTE scaling, 100 m here.
local function m(n) return FixedPoint.new(n) / 100 end
local eps = m(1) / 10
local function near(v, want) return v - want < eps and want - v < eps end
local function check(ok, what)
    if not ok and not failed then failed = what end
end

function onUpdate(self, dt)
    frames = frames + 1
    if frames == 5 then
        a, b = Entity.Find("Crate (2)"), Entity.Find("Crate (3)")
        local p = Entity.GetPosition(a)
        x0 = p.x
        bx = Entity.GetPosition(b).x
        cam = Camera.GetPosition()
        Animation.Play("lift")
        local function step()
            steps = steps + 1
            if steps < 3 then Animation.Play("step", { onComplete = step }) end
        end
        step()
        -- The player's camera is back once the cutscene is over: read it in onComplete.
        Cutscene.Play("pan", { onComplete = function() camEnd = Camera.GetPosition() end })
    end
    if frames == 10 then
        local p = Entity.GetPosition(a)
        Entity.SetPosition(a, Vec3.new(x0 + m(1) / 2, p.y, p.z))
    end
    if frames == 100 then
        local p, q, c = Entity.GetPosition(a), Entity.GetPosition(b), camEnd
        check(near(p.x, x0 + m(1) / 2), "x is not the script's")
        check(near(p.y, -m(4)), "y did not reach its key")
        check(near(q.x, bx + m(2)), "two steps did not add up")
        check(steps == 3, "steps " .. steps)
        check(near(c.x, cam.x) and near(c.y, cam.y), "the camera left its line")
        check(near(c.z, cam.z + m(2)), "the camera did not move 2 m")
        if failed then Debug.Log("BOOT FAIL: track axes: " .. failed) else Debug.Log("BOOT OK: track axes") end
    end
end
