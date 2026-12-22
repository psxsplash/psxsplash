-- Triangle canvas elements (tests/boot/fixture-uitriangle): the element type, its
-- rect, colour and visibility from Lua, and a cutscene whose UI tracks move "flat",
-- colour it and show "late". Prints "BOOT OK: ui triangle".
local frames, failed, canvas, done, over = 0, nil, nil, false, false
local function check(ok, what)
    if not ok and not failed then failed = what end
end
local function el(name) return UI.FindElement(canvas, name) end

function onUpdate(self, dt)
    frames = frames + 1
    if frames == 5 then
        canvas = UI.FindCanvas("tri")
        for _, name in ipairs({ "flat", "gouraud", "textured", "half", "shaded", "edge", "late" }) do
            check(el(name) >= 0 and UI.GetElementType(el(name)) == 5, name .. " is not a triangle")
        end
        check(UI.GetElementType(el("back")) == 1, "back is not a box")
        local x, y = UI.GetPosition(el("flat"))
        local w, h = UI.GetSize(el("flat"))
        check(x == 20 and y == 20 and w == 80 and h == 60, "rect of flat")
        -- A triangle keeps its place past the screen's edge.
        x = UI.GetPosition(el("edge"))
        check(x == -30, "x of edge is " .. tostring(x))
        local r, g, b = UI.GetColor(el("flat"))
        check(r == 240 and g == 160 and b == 40, "colour of flat")
        check(UI.IsVisible(el("flat")) and not UI.IsVisible(el("late")), "visibility at the start")
        -- Moving a stretched element keeps the size it had (it has the colour of what is behind it).
        w, h = UI.GetSize(el("wide"))
        check(w == 160 and h == 8, "size of wide is " .. tostring(w) .. ", " .. tostring(h))
        UI.SetPosition(el("wide"), 10, 226)
        x, y = UI.GetPosition(el("wide"))
        w, h = UI.GetSize(el("wide"))
        check(x == 10 and y == 226 and w == 160 and h == 8, "moved, wide is " .. tostring(w) .. " wide at " .. tostring(x))
        -- What only a drawn box or image has leaves a triangle alone.
        UI.SetFrame(el("textured"), 1)
        UI.SetProgress(el("flat"), 50)
        UI.SetText(el("flat"), "no")
        check(UI.GetFrame(el("textured")) == -1, "GetFrame of a triangle")
        Cutscene.Play("tracks", { onComplete = function() done = true end })
    end
    if done and not over then
        over = true
        local x, y = UI.GetPosition(el("flat"))
        check(x == 230 and y == 130, "the position track left it at " .. tostring(x) .. ", " .. tostring(y))
        local r, g, b = UI.GetColor(el("flat"))
        check(r == 40 and g == 200 and b == 80, "the colour track gave " .. tostring(r) .. ", " .. tostring(g) .. ", " .. tostring(b))
        check(UI.IsVisible(el("late")), "the visible track did not show late")
        if failed then Debug.Log("BOOT FAIL: ui triangle: " .. failed) else Debug.Log("BOOT OK: ui triangle") end
    end
    if frames == 600 and not over then Debug.Log("BOOT FAIL: ui triangle: no end of the cutscene") end
end
