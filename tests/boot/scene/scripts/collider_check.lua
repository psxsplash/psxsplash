-- On the Crate (a dynamic collider) in colliders.scene: its collision box goes
-- where the script puts the crate, and is there while the crate is hidden.
-- Prints BOOT OK: colliders.
local n, hits, failed, home, start = 0, 0, false, nil, nil

local function check(ok, what)
    if not ok then
        failed = true
        Debug.Log("BOOT FAIL colliders: " .. what .. ", " .. hits .. " hits")
    end
    hits = 0
end

function onCollideWithPlayer(self) hits = hits + 1 end

function onUpdate(self, dt)
    n = n + 1
    if n == 10 then
        home, start = Entity.GetPosition(self), Player.GetPosition()
        check(hits == 0, "the player starts in the crate")
        Entity.SetPosition(self, start)
    elseif n == 20 then
        check(hits > 0, "a crate put on the player does not touch him")
        Entity.SetPosition(self, Vec3.new(50, home.y, 50))
    elseif n == 22 then
        hits = 0
        Player.SetPosition(Vec3.new(home.x, start.y, home.z))
    elseif n == 32 then
        check(hits == 0, "the box stayed where the crate was")
        Entity.SetPosition(self, home)
    elseif n == 42 then
        check(hits > 0, "a crate put back does not touch the player")
        check(Entity.IsVisible(self), "a crate loads hidden")
        Entity.SetVisible(self, false)
        check(not Entity.IsVisible(self) and Entity.IsActive(self), "SetVisible(false) did not hide the crate alone")
    elseif n == 52 then
        check(hits > 0, "a hidden crate does not touch the player")
        Entity.SetActive(self, false)
        check(not Entity.IsVisible(self), "SetActive changed the visible switch")
    elseif n == 62 then
        check(hits == 0, "an inactive crate touches the player")
        Entity.SetActive(self, true)
        Entity.SetVisible(self, true)
        check(Entity.IsVisible(self), "SetVisible(true) did not show the crate")
        if not failed then Debug.Log("BOOT OK: colliders") end
    end
end
