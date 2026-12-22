-- What the API makes of the arguments a script can give it.
local failed = nil
local function check(ok, what)
    if not ok and not failed then failed = what end
end
local function raw(v) return type(v) == "table" and v._raw or nil end

function onSceneCreationEnd()
    local one = FixedPoint.new(1)
    local half = one / 2
    -- PSXMath: whole numbers stay whole, a FixedPoint anywhere gives a FixedPoint.
    check(PSXMath.Lerp(0, 10, 2) == 20, "Lerp of whole numbers")
    check(raw(PSXMath.Lerp(0, 10, half)) == 5 * 4096, "Lerp(0, 10, 0.5)")
    check(raw(PSXMath.Lerp(one, FixedPoint.new(-3), half)) == -4096, "Lerp to a negative")
    check(PSXMath.Clamp(5, 0, 3) == 3, "Clamp of whole numbers")
    check(raw(PSXMath.Clamp(half, 0, 3)) == 2048 and raw(PSXMath.Clamp(FixedPoint.new(9), 0, 3)) == 3 * 4096, "Clamp of a FixedPoint")
    check(PSXMath.Sign(-half) == -1 and PSXMath.Sign(half) == 1 and PSXMath.Sign(0) == 0, "Sign")
    check(raw(PSXMath.Abs(-half)) == 2048 and PSXMath.Abs(-4) == 4, "Abs")
    check(raw(PSXMath.Min(half, 1)) == 2048 and raw(PSXMath.Max(half, 1)) == 4096 and PSXMath.Max(2, 7) == 7, "Min and Max")
    check(raw(PSXMath.Min(half, 1000000)) == 2048, "Min with a number too large for a FixedPoint")
    check(raw(PSXMath.Lerp(FixedPoint.new(-300000), FixedPoint.new(300000), half)) == 0, "Lerp over a wide span")
    -- Persist
    Persist.Set("a", 7)
    check(Persist.Get("a") == 7, "Persist keeps a number")
    Persist.Set("a", half)
    check(Persist.Get("a") == 7, "Persist takes no FixedPoint")
    Persist.Set("a", nil)
    check(Persist.Get("a") == nil, "nil takes a key out of Persist")
    Persist.Set("a", true)
    check(Persist.Get("a") == 1, "Persist keeps true as 1")
    Persist.Set("a", false)
    check(not Persist.Get("a"), "false takes a key out of Persist")
    local long = "a key of more than thirty-one characters"
    for i = 1, 17 do Persist.Set(long, i) end
    Persist.Set("b", 1)
    check(Persist.Get(long) == nil and Persist.Get("b") == 1, "a long key takes no room")
    Persist.Set("b", nil)
    -- The camera
    Camera.FollowPsxPlayer(false)
    Camera.SetPosition(Vec3.new(0, 0, 0))
    Camera.SetRotation(Vec3.new(0, 0, 0))
    Camera.MoveForward(1)
    local z = Camera.GetPosition().z._raw
    check(z > 4000 and z < 4200, "Camera.MoveForward(1): " .. z)
    Camera.MoveBackward(one)
    check(PSXMath.Abs(Camera.GetPosition().z._raw) < 16, "Camera.MoveBackward of a FixedPoint")
    Camera.LookAt(one, 0, 0)
    local yaw = Camera.GetRotation().y._raw
    Camera.LookAt(Vec3.new(1, 0, 0))
    check(yaw ~= 0 and yaw == Camera.GetRotation().y._raw, "Camera.LookAt with a FixedPoint x: " .. yaw)
    -- The player
    Player.SetPosition(half, one, one)
    check(Player.GetPosition().x._raw == 2048, "Player.SetPosition of three FixedPoints")
    Player.SetPosition(4096, 0, 8192)
    check(Player.GetPosition().z._raw == 8192, "Player.SetPosition of three whole numbers")
    Player.SetPosition(4096, half, 8192)
    check(Player.GetPosition().x._raw == 4096 and Player.GetPosition().y._raw == 2048, "Player.SetPosition of both")
    Player.SetPosition(4096, {}, 8192)
    check(Player.GetPosition().y._raw == 2048, "Player.SetPosition of a table in the middle")
    -- Things that are not there
    check(Tile.ObjectAt(99) == nil, "Tile.ObjectAt of no object")
    check(Tile.MoveActor({}, 1, 1) == nil, "Tile.MoveActor of no actor")
    check(Net.RegisterActor({}) == false, "Net.RegisterActor of no actor")
    UI.DrawTriangle({0, 0}, {1, 1}, {2, 2})
    Audio.TellCDDA()
    local o = Entity.FindByIndex(0)
    if o then
        Entity.SetRotation(o, nil)
        local calls = 0
        Entity.ForEach(function() calls = calls + 1 error("on purpose") end)
        check(calls > 0, "Entity.ForEach goes on after an error")
    else
        check(false, "the scene has no object")
    end
    Debug.Log(half)
    Debug.Log(nil)
    Debug.Log(true)
    if failed then Debug.Log("BOOT FAIL: arguments: " .. failed) else Debug.Log("BOOT OK: arguments") end
end
