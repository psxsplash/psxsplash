-- Script of fixture-terrain: the player is put down on the terrain and
-- on a slab over it, and stands on the ground drawn there. The heights are the
-- grid's, on the triangles of its cells (raw units, Y down).
-- Prints BOOT OK: terrain only when every one held.
local SPOTS = {
    {153, -48, 280},
    {108, -36, -437},
    {-459, 83, 306},
    {630, -134, 98},
    {-445, 54, -556},
    {-52, 0, 779},
    {609, -82, -582},
    {-901, 118, 19},
    {369, -134, -328},
}
local HEIGHT = 74   -- the player's eye over its feet: 1.8 m
local FRAMES = 30   -- time to land
local frame, at, moved, bad = 0, 1, 0, 0

function onUpdate(self, dt)
    if bad < 0 then return end
    local s = SPOTS[at]
    if frame < 2 then
        Player.SetPosition(FixedPoint.newFromRaw(s[1]), FixedPoint.newFromRaw(s[2] + moved - HEIGHT - 8), FixedPoint.newFromRaw(s[3]))
    end
    frame = frame + 1
    if frame < FRAMES then return end
    local off = Player.GetPosition().y._raw + HEIGHT - s[2] - moved
    Debug.Log("TERRAIN " .. at .. " off " .. off)
    if off > 2 or off < -2 then bad = bad + 1 end
    frame = 0
    at = at + 1
    if at > #SPOTS then
        if moved == 0 then
            -- The floor goes where the terrain does.
            moved = 20
            local g = Entity.Find("Ground")
            local p = Entity.GetPosition(g)
            Entity.SetPosition(g, Vec3.new(p.x, p.y + FixedPoint.newFromRaw(moved), p.z))
            at = 1
            table.remove(SPOTS)  -- the slab stays
            return
        end
        Debug.Log(bad == 0 and "BOOT OK: terrain" or "BOOT FAIL terrain: " .. bad .. " heights off")
        bad = -1
    end
end
