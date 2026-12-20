-- Particle tracks boot check (scene script of cutscene-particles.scene). Three
-- emitters, none autoplays: Fountain (table index 0) is never driven, Sparks
-- (1) gets a cutscene track (Burst 7 at frame 10, Play at frame 30) and Spray
-- (2) an animation track (Burst 4 at frame 5). Before either plays nothing is
-- live; cparticles_crate.lua watches the tracks fire and passes.
function onSceneCreationEnd()
    local before = "sparks " .. Particles.Count("Sparks") .. " " .. tostring(Particles.IsPlaying("Sparks")) ..
                   " spray " .. Particles.Count("Spray") .. " fountain " .. Particles.Count("Fountain")
    if Particles.Count("Sparks") ~= 0 or Particles.IsPlaying("Sparks") or Particles.Count("Spray") ~= 0 then
        Debug.Log("BOOT FAIL cutscene particles: live before the tracks, " .. before)
        return
    end
    Debug.Log("CPARTICLES start " .. before)
    Cutscene.Play("Fx")
    Animation.Play("Puff")
end
