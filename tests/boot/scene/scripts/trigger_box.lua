-- The script of every Trigger in triggers.scene: logs enters and exits for
-- triggers_check.lua. Box 2 is one-shot: it turns itself off, with no exit.
function onTriggerEnter(index)
    _G.TB = _G.TB .. "+" .. index
    if index == 2 then
        if not Trigger.IsInside(2) then _G.TB = _G.TB .. "?" end
        Trigger.SetEnabled(2, false, false)
    end
end

function onTriggerExit(index)
    _G.TB = _G.TB .. "-" .. index
    if Trigger.IsInside(index) then _G.TB = _G.TB .. "?" end
end
