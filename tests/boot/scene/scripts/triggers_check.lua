-- Trigger box and interactable queries (tests/boot/fixture-triggers). On Hound,
-- an Interactable of radius 4 with the player in range. Boxes 0 and 1 are
-- around the player start, box 2 is where step 4 moves the player to.
-- trigger_box.lua logs "+index" on enter and "-index" on exit; onInteractEnter
-- and onInteractExit log "<" and ">". Passes with "BOOT OK: triggers".
local frames, failed = 0, false
local near = ""
_G.TB = ""

local function check(what, got, want)
    got, want = tostring(got), tostring(want)
    if got ~= want and not failed then
        failed = true
        Debug.Log("BOOT FAIL triggers: " .. what .. " is " .. got .. ", not " .. want)
    end
end

local function inside()
    local s = ""
    for _, i in ipairs({Trigger.GetInside()}) do s = s .. i end
    return s
end

function onInteractEnter(self)
    near = near .. "<"
    if not Interact.IsInside(self) then near = near .. "?" end
end

function onInteractExit(self)
    near = near .. ">"
    if Interact.IsInside(self) then near = near .. "?" end
end

local steps = {
    function(self)
        check("1 events", _G.TB, "+0+1")
        check("1 GetInside", inside(), "01")
        check("1 IsInside(1)", Trigger.IsInside(1), true)
        check("1 IsInside(2)", Trigger.IsInside(2), false)
        check("1 IsInside(nil)", Trigger.IsInside(nil), false)
        check("1 IsEnabled(2)", Trigger.IsEnabled(2), true)
        check("1 IsEnabled(3)", Trigger.IsEnabled(3), false)
        check("1 interact events", near, "<")
        check("1 Interact.IsInside", Interact.IsInside(self), true)
        check("1 GetTarget", Interact.GetTarget() == self, true)
        Trigger.SetEnabled(0, false)
        check("1 IsInside(0) once off", Trigger.IsInside(0), false)
        check("1 IsEnabled(0) once off", Trigger.IsEnabled(0), false)
        Interact.SetEnabled(self, false)
        check("1 Interact.IsInside once off", Interact.IsInside(self), false)
        check("1 GetTarget once off", Interact.GetTarget(), nil)
    end,
    function(self)
        check("2 events", _G.TB, "+0+1-0")
        check("2 interact events", near, "<>")
        Trigger.SetEnabled(1, false, false)
        Interact.SetEnabled(self, true)
    end,
    function(self)
        check("3 events", _G.TB, "+0+1-0")
        check("3 GetInside", select("#", Trigger.GetInside()), 0)
        check("3 interact events", near, "<><")
        Trigger.SetEnabled(0, true)
        Trigger.SetEnabled(1, true, false)
    end,
    function(self)
        check("4 events", _G.TB, "+0+1-0+0")
        check("4 GetInside", inside(), "01")
        local p = Player.GetPosition()
        p.x = p.x + FixedPoint.new(4) / 100
        Player.SetPosition(p)
    end,
    function(self)
        check("5 events", _G.TB, "+0+1-0+0+2-0-1")
        check("5 GetInside", select("#", Trigger.GetInside()), 0)
        check("5 IsEnabled(2)", Trigger.IsEnabled(2), false)
        check("5 interact events", near, "<><>")
        check("5 GetTarget", Interact.GetTarget(), nil)
        if not failed then Debug.Log("BOOT OK: triggers") end
    end,
}

function onUpdate(self, dt)
    frames = frames + 1
    if failed or frames % 20 ~= 0 then return end
    local step = steps[frames / 20]
    if step then step(self) end
end
