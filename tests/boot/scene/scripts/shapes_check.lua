-- Trigger and interactable shapes (tests/boot/fixture-shapes). The player stands
-- still. Triggers 0 (box) and 1 (cylinder) have the same bounds, their corner
-- over the player: only the box has them inside. 2 (cylinder) and 3 (sphere)
-- share bounds too, closer and above the head: only the cylinder does. 4 is that
-- sphere lowered to chest height. Hound (box) and Bone (sphere) are Interactables
-- of radius 1 the same way off: only Hound's sides are near enough.
-- Passes with "BOOT OK: shapes".
local frames = 0

function onUpdate(self, dt)
    frames = frames + 1
    if frames ~= 20 then return end
    local got = ""
    for _, i in ipairs({Trigger.GetInside()}) do got = got .. i end
    got = got .. " " .. tostring(Interact.IsInside(Entity.Find("Hound"))) .. " " .. tostring(Interact.IsInside(Entity.Find("Bone")))
    if got == "024 true false" then
        Debug.Log("BOOT OK: shapes")
    else
        Debug.Log("BOOT FAIL shapes: " .. got .. ", not 024 true false")
    end
end
