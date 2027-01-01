-- UI images that play an animation of their sprite sheet (tests/boot/fixture-uianim): from
-- the start, when a script says so, and not while they are hidden. `burst` shows cells 1 to
-- 3 for 4 vsyncs each, once; `twinkle` cells 0 to 3 for 6 and `snow` cells 4 to 7 for 3, over
-- and over. Passes with "BOOT OK: uianim".
local hud, later, auto, waits, tv, still, once
local n, vsyncs, time, failed = 0, 0, 0, false
local began  -- when the step that plays something began

local function is(what, got, want)
    if got == want or failed then return end
    failed = true
    Debug.Log("BOOT FAIL uianim: update " .. n .. ": " .. what .. " is " .. tostring(got) .. ", not " .. tostring(want))
end

function onCreate(self)
    hud, later = UI.FindCanvas("hud"), UI.FindCanvas("later")
    auto, waits = UI.FindElement(hud, "auto"), UI.FindElement(hud, "waits")
    tv, still = UI.FindElement(hud, "tv"), UI.FindElement(hud, "still")
    once = UI.FindElement(later, "once")
end

local steps = {
    [20] = function()
        is("waits", UI.GetFrame(waits), 2)
        is("waits plays", UI.IsAnimPlaying(waits), false)
        is("auto plays", UI.IsAnimPlaying(auto), true)
        is("still plays", UI.IsAnimPlaying(still), false)
        is("PlayAnim of an image without one", UI.PlayAnim(still), false)
        is("PlayAnim of another sheet's", UI.PlayAnim(still, "snow"), false)
        is("PlayAnim of a name nothing has", UI.PlayAnim(still, "nope"), false)
        is("still", UI.GetFrame(still), 3)
        is("PlayAnim", UI.PlayAnim(waits), true)
        is("waits, just started", UI.GetFrame(waits), 1)
        began = vsyncs
    end,
    [40] = function()
        is("waits, at its end", UI.GetFrame(waits), 3)
        is("waits plays at its end", UI.IsAnimPlaying(waits), false)
        -- Again, and by name on an image that has none of its own.
        UI.PlayAnim(waits)
        is("waits, again", UI.GetFrame(waits), 1)
        UI.StopAnim(waits)
        is("PlayAnim by name", UI.PlayAnim(still, "twinkle"), true)
        -- A cell set by a script ends the animation.
        UI.SetFrame(tv, 2)
        is("tv plays after SetFrame", UI.IsAnimPlaying(tv), false)
    end,
    [60] = function()
        is("waits, stopped", UI.GetFrame(waits), 1)
        is("tv, its cell set", UI.GetFrame(tv), 2)
        is("still plays twinkle", UI.IsAnimPlaying(still), true)
        is("PlayAnim of the one it plays", UI.PlayAnim(still, "twinkle"), true)
        UI.PlayAnim(still, "twinkle", true)
        is("still, restarted", UI.GetFrame(still), 0)
        -- On a hidden canvas nothing has moved.
        is("once plays", UI.IsAnimPlaying(once), true)
        is("once, hidden", UI.GetFrame(once), 0)
        UI.SetCanvasVisible(later, true)
    end,
    [90] = function()
        is("once, shown, at its end", UI.GetFrame(once), 3)
        is("once plays at its end", UI.IsAnimPlaying(once), false)
        if not failed then Debug.Log("BOOT OK: uianim") end
    end,
}

function onUpdate(self, dt)
    n = n + 1
    time = time + dt
    vsyncs = time / 2048  -- numbers are whole
    if n > 1 and not failed then
        -- The draw before this has shown the cell for the time that has gone by, whatever the frame rate.
        is("auto", UI.GetFrame(auto), (vsyncs / 6) % 4)
        if n <= 40 then is("tv", UI.GetFrame(tv), 4 + (vsyncs / 3) % 4) end
        if n > 20 and n <= 40 then
            local cell = (vsyncs - began) / 4
            is("waits", UI.GetFrame(waits), 1 + (cell < 2 and cell or 2))
        end
    end
    if steps[n] and not failed then steps[n]() end
end
