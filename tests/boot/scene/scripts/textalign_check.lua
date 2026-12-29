-- Texts at the left, the centre and the right of their rects. After 60 updates
-- they are longer: tests/boot/textalign_look.lua measures them on the screen
-- before and after.
local n = 0

function onUpdate()
    n = n + 1
    if n ~= 60 then return end
    local hud = UI.FindCanvas("hud")
    for _, a in ipairs({"left", "center", "right"}) do
        UI.SetText(UI.FindElement(hud, "sys_" .. a), "HHHHH")
        UI.SetText(UI.FindElement(hud, "font_" .. a), "longer text")
    end
    UI.SetText(UI.FindElement(hud, "stretched"), "longer text")
    UI.SetText(UI.FindElement(hud, "off"), "longer text")
end
