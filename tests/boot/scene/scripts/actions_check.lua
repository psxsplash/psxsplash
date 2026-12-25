-- Player actions check (tests/boot/fixture-actions): the action table, player
-- properties and stick inputs from Lua, and the v33 header values the scene
-- carries (turn speed 210.9375 deg/s = 160, toggle sprint, stick buttons 0.25 =
-- 32). Passes with "BOOT OK: actions" and leaves L1/R1 strafing (on a digital
-- pad they still turn too) and jump off, for a pad-driven run to measure.
local frames = 0
local failed = nil

local function check(ok, what)
    if not ok and not failed then failed = what end
end

local function list(t)
    local s = ""
    for i = 1, #t do s = s .. t[i] .. " " end
    return s
end

local function same(t, want)
    if #t ~= #want then return false end
    for i = 1, #want do
        if t[i] ~= want[i] then return false end
    end
    return true
end

function onUpdate(self, dt)
    frames = frames + 1
    if frames ~= 30 then return end

    check(Input.LSUP == 16 and Input.LSDOWN == 17 and Input.LSLEFT == 18 and Input.LSRIGHT == 19, "LS constants")
    check(Input.RSUP == 20 and Input.RSDOWN == 21 and Input.RSLEFT == 22 and Input.RSRIGHT == 23, "RS constants")
    check(PlayerAction.Forward == 0 and PlayerAction.Jump == 8 and PlayerAction.Sprint == 9, "PlayerAction")

    -- From the pack (splashpack v33).
    check(Player.GetProperty(PlayerProperty.TurnSpeed)._raw == 160, "pack turn speed")
    check(Player.GetProperty(PlayerProperty.SprintMode) == PlayerSprint.Toggle, "pack sprint mode")
    check(Input.GetAnalogDeadZone()._raw == 1032, "pack stick threshold")

    -- Built-in bindings on Redux's digital pad.
    check(same(Player.GetAction(PlayerAction.Jump), {Input.CROSS}), "default jump " .. list(Player.GetAction(PlayerAction.Jump)))
    check(same(Player.GetAction(PlayerAction.TurnLeft), {Input.L1}), "default turn")
    check(same(Player.GetAction(PlayerAction.Sprint), {Input.SQUARE}), "default sprint")

    Player.SetAction(PlayerAction.Jump, nil)
    check(#Player.GetAction(PlayerAction.Jump) == 0, "jump off")
    Player.SetAction(PlayerAction.Forward, Input.TRIANGLE)
    check(same(Player.GetAction(PlayerAction.Forward), {Input.TRIANGLE}), "single input")
    Player.SetAction(PlayerAction.StrafeLeft, {Input.LSLEFT, Input.L1})
    check(same(Player.GetAction(PlayerAction.StrafeLeft), {Input.L1, Input.LSLEFT}), "list " .. list(Player.GetAction(PlayerAction.StrafeLeft)))
    Player.ResetActions()
    check(same(Player.GetAction(PlayerAction.Jump), {Input.CROSS}), "reset")
    check(same(Player.GetAction(PlayerAction.Forward), {Input.UP}), "reset forward")

    local move = Player.GetProperty(PlayerProperty.MoveSpeed)
    Player.SetProperty(PlayerProperty.MoveSpeed, 1)
    check(Player.GetProperty(PlayerProperty.MoveSpeed)._raw == 4096, "move speed")
    Player.SetProperty(PlayerProperty.MoveSpeed, move)
    check(Player.GetProperty(PlayerProperty.MoveSpeed)._raw == move._raw, "move speed back")
    local jump = Player.GetProperty(PlayerProperty.JumpVelocity)
    Player.SetProperty(PlayerProperty.JumpVelocity, 3)
    check(Player.GetProperty(PlayerProperty.JumpVelocity)._raw == 3 * 4096, "jump velocity")
    Player.SetProperty(PlayerProperty.JumpVelocity, jump)

    Input.SetAnalogDeadZone(1)
    check(Input.GetAnalogDeadZone()._raw == 4096, "threshold 1")
    Input.SetAnalogDeadZone(nil)
    check(Input.GetAnalogDeadZone()._raw == 2064, "threshold default")
    Input.SetAnalogDeadZone(0)
    check(Input.GetAnalogDeadZone()._raw == 32, "threshold floor")
    -- No stick on a digital pad: never held.
    check(not Input.IsHeld(1, Input.LSUP), "LSUP held on a digital pad")

    Player.SetProperty(PlayerProperty.SprintMode, PlayerSprint.Hold)
    check(Player.GetProperty(PlayerProperty.SprintMode) == PlayerSprint.Hold, "sprint mode")
    Player.SetProperty(PlayerProperty.SprintMode, PlayerSprint.Toggle)

    -- Left for a pad-driven run: L1/R1 strafe, the D-pad sideways and jump do nothing.
    Player.SetAction(PlayerAction.StrafeLeft, {Input.L1})
    Player.SetAction(PlayerAction.StrafeRight, {Input.R1})
    Player.SetAction(PlayerAction.Jump, nil)

    if failed then
        Debug.Log("BOOT FAIL actions: " .. failed)
    else
        Debug.Log("BOOT OK: actions")
    end
end
