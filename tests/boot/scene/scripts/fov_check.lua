-- Starting field of view: boot.sh passes when "BOOT OK: fov" is printed.
-- mkfov.py writes the scenes, each with `expect` (the H it must start with)
-- and `leave` (what it does to the camera before loading the next one).
local frames = 0

function onUpdate(self, dt)
    frames = frames + 1
    if frames == 1 then
        local h = Camera.GetH()
        if h ~= expect then
            Debug.Log("BOOT FAIL fov: scene " .. index .. " starts at H " .. h .. ", not " .. expect)
            frames = 100000
            return
        end
        Debug.Log("fov: scene " .. index .. " starts at H " .. h)
        if leave == "seth" then
            Camera.SetH(200)
        elseif leave == "fixed" then
            Background.Show("Fixed")
        elseif leave == "cutscene" then
            Cutscene.Play("zoom")
        end
    elseif frames == 40 then
        if (leave == "fixed" and Camera.GetH() ~= 400) or (leave == "cutscene" and Camera.GetH() ~= 500) then
            Debug.Log("BOOT FAIL fov: scene " .. index .. " " .. leave .. " left H at " .. Camera.GetH())
        elseif last then
            Debug.Log("BOOT OK: fov")
        else
            Scene.Load(index + 1)
        end
    end
end
