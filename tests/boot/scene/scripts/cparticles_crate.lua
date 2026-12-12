-- On the crate of cutscene-particles.scene: each update notes what the
-- particle tracks did. Passes (BOOT OK: cutscene particles) when, by update
-- 240, Sparks held exactly the cutscene's burst of 7 while not playing, then
-- played (the Play key), Spray held the animation's burst of 4, and Fountain
-- stayed idle with nothing live (a track resolved to index 0 would hit it).
local n = 0
local burst, played, puff, fountain = false, false, false, true
function onUpdate(self, dt)
    n = n + 1
    local sc, sp = Particles.Count("Sparks"), Particles.IsPlaying("Sparks")
    if sc == 7 and not sp and not played then burst = true end
    if sp then played = true end
    if Particles.Count("Spray") == 4 then puff = true end
    if Particles.Count("Fountain") ~= 0 or Particles.IsPlaying("Fountain") then fountain = false end
    if n == 240 then
        local got = "burst " .. tostring(burst) .. " played " .. tostring(played) .. " puff " .. tostring(puff) ..
                    " fountain idle " .. tostring(fountain)
        if burst and played and puff and fountain then
            Debug.Log("CPARTICLES " .. got)
            Debug.Log("BOOT OK: cutscene particles")
        else
            Debug.Log("BOOT FAIL cutscene particles: " .. got)
        end
    end
end
