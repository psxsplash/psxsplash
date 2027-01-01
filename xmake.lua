-- The Makefile builds everything with -Os; match it, psxsplash has to fit a
-- scene in 2 MB of RAM.
add_cxflags("-Os", {force = true})
add_cflags("-Os", {force = true})

includes("third_party/nugget/psyqo-lua")

-- Engine subsystems and the sources each one adds, as in the Makefile and
-- src/features.hh.
local all_features = {"bootlogo", "net", "ui", "sprites", "skin", "cutscene", "lights", "streaming",
                      "memcard", "nav", "agents", "collision", "shadows", "backgrounds", "shine",
                      "particles", "movie", "music", "terrain"}
local feature_srcs = {
    bootlogo = {"src/bootlogo.cpp"},
    agents = {"src/scene/sceneagents.cpp", "src/luaapi/agent.cpp"},
    net = {"src/sio1.cpp", "src/pcdrvsocket.cpp", "src/netlink.cpp", "src/nettest.cpp", "src/networkmanager.cpp",
           "src/luatableserializer.cpp", "src/luaapi/net.cpp"},
    ui = {"src/uisystem.cpp", "src/ui/uirender.cpp", "src/ui/uianim.cpp", "src/loadingscreen.cpp", "src/luaapi/ui.cpp"},
    sprites = {"src/spritesystem.cpp", "src/spritemath.cpp", "src/tilesystem.cpp", "src/tilemath.cpp",
               "src/luaapi/sprite.cpp", "src/luaapi/tile.cpp"},
    skin = {"src/skinmesh.cpp", "src/skinpose.cpp", "src/render/skinned.cpp", "src/luaapi/skinnedanim.cpp"},
    cutscene = {"src/cutscene.cpp", "src/interpolation.cpp", "src/animation.cpp", "src/luaapi/cutscene.cpp"},
    lights = {"src/lightmath.cpp", "src/render/lights.cpp", "src/luaapi/light.cpp"},
    streaming = {"src/streamreader.cpp", "src/streamselftest.cpp", "src/worldstreamer.cpp",
                 "src/streamplanner.cpp"},
    memcard = {"src/memorycardmanager.cpp", "src/luatableserializer.cpp", "src/luaapi/memcard.cpp"},
    collision = {"src/collision.cpp", "src/luaapi/collision.cpp"},
    shadows = {"src/shadowrender.cpp"},
    shine = {"src/render/shine.cpp"},
    movie = {"src/movieplayer.cpp", "src/movietexture.cpp", "src/srt.cpp",
             "src/scene/scenemovie.cpp", "src/luaapi/movie.cpp"},
    terrain = {"src/terrain.cpp", "src/terrainrender.cpp"},
    backgrounds = {"src/backgroundsystem.cpp", "src/backgroundmath.cpp", "src/luaapi/background.cpp"},
    particles = {"src/particlesystem.cpp", "src/luaapi/particles.cpp"},
    music = {"src/songplayer.cpp", "third_party/nugget/players/xmplayer/xmplayer.c", "src/luaapi/music.cpp"},
}

option("features", {type = "string",
    description = "Engine subsystems to compile in, comma separated (unset: all; none: the smallest engine). Known: "
        .. table.concat(all_features, ",")})
option("noparser", {default = false,
    description = "Link Lua without its parser; scripts must be precompiled bytecode"})
option("profiler", {default = false, description = "Per-frame profiler overlay and PCSX variable export"})
option("sio1echo", {default = false, description = "Raw SIO1 link self-test in place of the game loop (needs net)"})
option("nettest", {default = false, description = "In-RAM NetLink protocol self-test in place of the game loop (needs net)"})
option("streamtest", {default = false, description = "Stream the splashpack back forever and checksum it (needs streaming)"})
option("streamlog", {default = false, description = "Print streamed-world region attach/detach events"})
option("ot_size", {type = "string", description = "Ordering table size"})
option("bump_size", {type = "string", description = "Bump allocator size"})

-- Description scope cannot raise, so bad option combinations are collected
-- here and reported when the target is configured.
local config_errors = {}

local function selected_features()
    local selected = {}
    local value = get_config("features")
    -- An unset string option reads nil before configuring and false after.
    if not value then
        for _, f in ipairs(all_features) do selected[f] = true end
    else
        for f in tostring(value):gmatch("[^%s,]+") do
            if f ~= "none" then
                if not table.contains(all_features, f) then
                    table.insert(config_errors, "unknown feature " .. f .. ", known: " .. table.concat(all_features, ","))
                end
                selected[f] = true
            end
        end
    end
    -- Agents path along nav regions.
    if selected.agents then selected.nav = true end
    -- Particles are cut from sprite sheets.
    if selected.particles then selected.sprites = true end
    return selected
end

-- Every build is its own target with its own file, so building one never
-- overwrites another: psxsplash, and the same engine with on-screen overlays,
-- -perf (FPS counter, heap bar and profiler), -rooms (room wireframe) and -perf-rooms.
-- Each reads a Redux `authoring` image (tools/mkdisc.py) from the drive, or
-- over PCdrv as psxsplash.bin. Without the bootlogo feature each name ends in
-- -nologo. `xmake` builds them all; `xmake build psxsplash-perf.ps-exe` builds one.
local variants = {
    {name = "psxsplash"},
    {name = "psxsplash-perf", perf = true},
    {name = "psxsplash-rooms", rooms = true},
    {name = "psxsplash-perf-rooms", perf = true, rooms = true},
}

local nologo = not selected_features().bootlogo

for _, variant in ipairs(variants) do
    local name = variant.name .. (nologo and "-nologo" or "")
    target(name, function()
        add_rules("psyqo-lua.app")
        -- -O2 for the renderer, as in the Makefile.
        local o2 = {cxflags = "-O2", force = {cxflags = "-O2"}}
        add_files("src/renderer.cpp", "src/render/triangles.cpp", "src/render/clip.cpp", "src/render/fog.cpp",
                  "src/render/rooms.cpp", o2)
        add_files("src/main.cpp", "src/screenfx.cpp", "src/palettecycler.cpp", "src/splashpack.cpp", "src/camera.cpp", "src/screenmode.cpp",
                  "src/worldcollision.cpp", "src/navregion.cpp", "src/random.cpp", "src/luautility.cpp",
                  "src/lua.cpp", "src/luaapi.cpp",
                  "src/luaapi/helpers.cpp", "src/luaapi/actor.cpp", "src/luaapi/entity.cpp", "src/luaapi/vec3.cpp",
                  "src/luaapi/input.cpp", "src/luaapi/camera.cpp", "src/luaapi/audio.cpp", "src/luaapi/debug.cpp",
                  "src/luaapi/math.cpp", "src/luaapi/scene.cpp", "src/luaapi/persist.cpp", "src/luaapi/interact.cpp",
                  "src/luaapi/player.cpp",
                  "src/isqrt.cpp", "src/luadebug.cpp", "src/scenemanager.cpp",
                  "src/scene/sceneinit.cpp", "src/scene/sceneload.cpp", "src/scene/sceneevents.cpp", "src/scene/sceneperfmap.cpp",
                  "src/fileloader.cpp",
                  "src/audiomanager.cpp", "src/reverb.cpp", "src/controls.cpp", "src/profiler.cpp", "src/bvh.cpp",
                  "src/memoverlay.cpp", "src/spawnpool.cpp", "src/musicmanager.cpp", "src/psexetag.cpp")

        local features = selected_features()
        local added = {}
        for _, f in ipairs(all_features) do
            add_defines("PSXSPLASH_FEATURE_" .. f:upper() .. "=" .. (features[f] and "1" or "0"))
            if features[f] then
                for _, src in ipairs(feature_srcs[f] or {}) do
                    if not added[src] then
                        if src:startswith("src/render/") then add_files(src, o2) else add_files(src) end
                        added[src] = true
                    end
                end
            end
        end

        -- psyqo-paths has no xmake target: the archive manager and its
        -- decompressors, and for movies the player and its decoder, are the
        -- parts of libpsyqo-paths.a the Makefile's link pulls in.
        add_files("third_party/nugget/psyqo-paths/src/archive-manager.cpp",
                  "third_party/nugget/ucl-demo/n2e-d.S", "third_party/nugget/lz4/lz4.c")
        if features.movie then
            add_files("third_party/nugget/psyqo-paths/src/str-player.cpp")
            add_files("third_party/nugget/bsdec/bsdec.c", {cflags = "-O3"})
            add_files("third_party/nugget/common/crt0/clz.c")
        end
        if variant.perf then add_defines("PSXSPLASH_MEMOVERLAY", "PSXSPLASH_FPSOVERLAY") end
        if variant.rooms then add_defines("PSXSPLASH_ROOM_DEBUG") end
        if variant.perf or has_config("profiler") then add_defines("PSXSPLASH_PROFILER") end
        if has_config("sio1echo") then
            if not features.net then table.insert(config_errors, "sio1echo needs the net feature") end
            add_defines("PSXSPLASH_SIO1_ECHO")
        end
        if has_config("nettest") then
            if not features.net then table.insert(config_errors, "nettest needs the net feature") end
            add_defines("PSXSPLASH_NETTEST")
        end
        if has_config("streamtest") then
            if not features.streaming then table.insert(config_errors, "streamtest needs the streaming feature") end
            add_defines("PSXSPLASH_STREAM_SELFTEST")
        end
        if has_config("streamlog") then add_defines("PSXSPLASH_STREAM_LOG") end
        if has_config("ot_size") then add_defines("OT_SIZE=" .. get_config("ot_size")) end
        if has_config("bump_size") then add_defines("BUMP_SIZE=" .. get_config("bump_size")) end
        if has_config("noparser") then add_values("psyqo-lua.noparser", true) end

        on_config(function(target)
            if #config_errors > 0 then
                raise(table.concat(config_errors, "; "))
            end
        end)

        -- Send Lua's allocator through the OOM-logging wrapper in src/lua.cpp.
        -- This has to come after psyqo-lua's own luaI_realloc definition.
        add_ldflags("-Wl,--defsym,luaI_realloc=lua_oom_realloc", {force = true})

        -- The top of RAM the heap leaves to the stack; see the Makefile.
        add_ldflags("-Wl,--defsym=__stack_reserve=0x8000", {force = true})
    end)

    target(name .. ".ps-exe", function()
        add_deps(name)
        add_rules("ps-exe")
    end)
end
