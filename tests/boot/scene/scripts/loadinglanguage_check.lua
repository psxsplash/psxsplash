-- Goes back and forth between two scenes with a loading screen, each time in
-- the next language: tests/boot/loadinglanguage_look.lua reads the screen.
local languages = {"fr", "it", "de", "en"}
local n = 0

function onUpdate()
    n = n + 1
    if n ~= 30 then return end
    local step = (Persist.Get("step") or 0) + 1
    if step > #languages then return end
    Persist.Set("step", step)
    Strings.SetLanguage(languages[step])
    Scene.Load(step % 2)
end
