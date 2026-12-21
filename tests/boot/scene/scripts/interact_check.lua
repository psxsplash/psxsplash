-- Interaction rebinding check (tests/boot/fixture-interact). Hound is an
-- Interactable exported with Circle, in range of the player; pad/interact_press.lua
-- presses Circle and Triangle in turn. Four phases of four presses each:
--   unset:    Circle uses it, Triangle does not (the exported button)
--   Triangle: Player.SetAction(PlayerAction.Interact, {Input.TRIANGLE}): the reverse
--   nil:      neither does
--   reset:    Player.ResetActions(): Circle again
-- Passes with "BOOT OK: interact".
local frames = 0
local failed = nil
local phase = 1
local presses, lastPress = 0, 0
local viaCircle, viaTriangle = 0, 0
local names = {"unset", "triangle", "nil", "reset"}

local function check(ok, what)
    if not ok and not failed then failed = what end
end

local function finish()
    if failed then
        Debug.Log("BOOT FAIL interact: " .. failed)
    else
        Debug.Log("BOOT OK: interact")
    end
    phase = 0
end

function onInteract(self)
    if Input.IsPressed(1, Input.CIRCLE) then viaCircle = viaCircle + 1 end
    if Input.IsPressed(1, Input.TRIANGLE) then viaTriangle = viaTriangle + 1 end
end

function onUpdate(self, dt)
    frames = frames + 1
    if frames == 2 then
        check(PlayerAction.Interact == 10, "PlayerAction.Interact")
        check(Player.GetAction(PlayerAction.Interact) == nil, "unset GetAction is not nil")
    end
    if phase == 0 then return end
    if frames > 3000 then
        check(false, "timed out in phase " .. names[phase])
        finish()
        return
    end
    if Input.IsPressed(1, Input.CIRCLE) or Input.IsPressed(1, Input.TRIANGLE) then
        presses = presses + 1
        lastPress = frames
    end
    -- Settle a phase a few frames after its fourth press, away from any press.
    if presses < 4 or frames - lastPress < 5 then return end
    local n = names[phase]
    if phase == 1 or phase == 4 then
        check(viaCircle == 2 and viaTriangle == 0, n .. ": circle " .. viaCircle .. " triangle " .. viaTriangle)
    elseif phase == 2 then
        check(viaCircle == 0 and viaTriangle == 2, n .. ": circle " .. viaCircle .. " triangle " .. viaTriangle)
    else
        check(viaCircle == 0 and viaTriangle == 0, n .. ": circle " .. viaCircle .. " triangle " .. viaTriangle)
    end
    presses, viaCircle, viaTriangle = 0, 0, 0
    phase = phase + 1
    if phase == 2 then
        Player.SetAction(PlayerAction.Interact, {Input.TRIANGLE})
        local b = Player.GetAction(PlayerAction.Interact)
        check(b ~= nil and #b == 1 and b[1] == Input.TRIANGLE, "GetAction after set")
    elseif phase == 3 then
        Player.SetAction(PlayerAction.Interact, nil)
        local b = Player.GetAction(PlayerAction.Interact)
        check(b ~= nil and #b == 0, "GetAction after nil")
    elseif phase == 4 then
        Player.ResetActions()
        check(Player.GetAction(PlayerAction.Interact) == nil, "GetAction after reset")
    else
        finish()
    end
end
