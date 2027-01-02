# Boot test

`boot.sh` runs the engine in headless pcsx-redux on the scene in `fixture/` and passes once the
scene's Lua script prints `BOOT OK: 60 frames`, which it does from `onUpdate` on the 60th frame,
and the engine says it read its archive over PCdrv. The fixture is packed into an image with
`tools/mkdisc.py` and PCSX-Redux's `authoring` tool, and the engine reads it as `psxsplash.bin`
over PCdrv with no disc, the way SplashEdit's Play runs it. CI runs it on every push and pull
request.

    make
    make -C third_party/nugget/openbios
    tests/boot/fetch-redux.sh /tmp/redux
    tests/boot/fetch-authoring.sh /tmp/authoring
    tests/boot/boot.sh /tmp/redux/squashfs-root/AppRun third_party/nugget/openbios/openbios.bin psxsplash.ps-exe /tmp/authoring/authoring

Before it packs the image, `boot.sh` has `unused.py` write into the scene's packs which features the scene
doesn't use, as SplashEdit does for a game. The engine gives their memory to the heap and fills it with
`break` instructions first, so every fixture also tests that nothing it does calls into them.
`BOOT_UNUSED=0` leaves the packs alone.

A second fixture, `fixture-cutscene/`, plays two cutscenes chained through `onComplete` with keys on
their last frame, under frames slow enough that a tick never lands on that frame:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 300 tests/boot/fixture-cutscene 'BOOT OK: cutscenes'

`fixture-fov/` walks nine scenes and checks the projection H each starts with: a scene's own field of
view (the header's `projectionH`), back to 120 after it, and a `Camera.SetH` carried over between
scenes that have none, leaving through a Fixed camera and a cutscene's Camera H on the way. Built by
`tests/boot/scene/mkfov.py <splashpack-cli> tests/boot/fixture-fov` (delete its `psxsplash.bin`):

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 300 tests/boot/fixture-fov 'BOOT OK: fov'

`luadebug.sh` drives the Lua debugger (`src/debug/luadebug.hh`) the way SplashEdit's Play does, on
`fixture-luadebug/`: its `luabp.txt`, a host file beside `psxsplash.bin`, sets a breakpoint on line
11 of the boot script; the run must stop there with the local `answer` = 42, ignore a resume meant
for another stop, step to line 12 with the global `marker` = 43, then continue to
`BOOT OK: luadebug 43`. With `NOBP=1` it runs without `luabp.txt`: no debugger, no stop, the same
pass line.

    tests/boot/luadebug.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120

A third, `fixture-particles/`, has two particle emitters (splashpack v32): its scene script finds
them by name, checks which one autoplays and bursts the other; the crate's script stops the playing
one from Lua at update 240 and passes once its particles have all lived out their lifetime:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 300 tests/boot/fixture-particles 'BOOT OK: particles'

`fixture-agents/` has a crate, Hound, following another, Bone, with `Agent.SetTarget` (called
again every frame). `onTargetReached` must fire once on the catch, then once more after the script
moves Bone 6 m away at update 240:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 300 tests/boot/fixture-agents 'BOOT OK: agents'

`fixture-agentway/` measures the way Hound takes with `Agent.MoveTo`: around a pillar at most a quarter
longer than the straight line, across the free floor at most 3%. Build it with
`splashpack-cli build tests/boot/scene/agentway.scene -o <dir>` and copy the three files:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-agentway 'BOOT OK: agent way'

`fixture-callbacks/` is the scene of `fixture-agents` with a cutscene and an animation of 10 frames: a callback must
go to the play it was given to, a cutscene name that does not exist must leave the running one alone,
and Hound must get `onTargetSeen` once when Bone, which it has heard, comes into sight, and walk once to
where Bone was. Build it with
`splashpack-cli build tests/boot/scene/callbacks.scene -o <dir>` and copy the three files:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 300 tests/boot/fixture-callbacks 'BOOT OK: callbacks'

`fixture-pause/` pauses a cutscene, a looping animation and a skinned clip for 78 updates: nothing may
move, no event may fire, and each must go on from there with its `onComplete` and loop. Build it with
`splashpack-cli build tests/boot/scene/pause.scene -o <dir>` and copy the three files:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-pause 'BOOT OK: pause'

`fixture-colliders/` has a crate with a dynamic collider that a script puts on the player, away and
back: its collision box must go along, and stay while `Entity.SetVisible` hides the crate. Built from `tests/boot/scene/colliders.scene` as the one above:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-colliders 'BOOT OK: colliders'

`inspect.lua` reads `g_inspect` (`src/scene/inspectblock.hh`) out of the running engine's RAM, the way the
editor's live inspector does: the block must be there once, name every object of `fixture-agents`,
and Hound's position must change as it walks:

    BOOT_DOFILE=tests/boot/inspect.lua tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-agents 'BOOT OK: inspect'

`fixture-cutscene-particles/` drives emitters from particle tracks (TrackType 24). Its three
emitters are mesh-less and none autoplays: a cutscene bursts 7 on `Sparks` (table index 1) at frame
10 and plays it at frame 30, an animation bursts 4 on `Spray` (index 2) at frame 5, and `Fountain`
(index 0) is never driven. The scene script plays both; the crate's script passes once Sparks has
held exactly the burst while stopped and then played, Spray has held its burst, and Fountain stayed
idle. An engine without particle tracks skips them and prints `BOOT FAIL cutscene particles`:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 300 tests/boot/fixture-cutscene-particles 'BOOT OK: cutscene particles'

`fixture-timeline-events/` drives rooms and the scene script from room tracks (TrackType 25) and Lua
event tracks (26). It has two rooms (`Room West` 0, `Room East` 1) and three named events whose ids
are not their list positions (Door 3, Alarm 1, Bell 7), which the export hands to scripts as
`TimelineEvents`. Cutscene `Doors` hides room 1 at frame 10 and fires Door -7, Alarm 250, then Door 2
and Bell 9 on one frame; animation `Ping` fires Bell 42 and Alarm 99. The Door 2 callback stops
`Doors` and plays `Tail` (Alarm 5 at frame 0), the Bell 42 callback stops `Ping`. The crate's script
passes when `onTimelineEvent` got `3:-7 7:42 1:250 3:2 done 7:9 1:5` (built from the constants'
names; `done` is the stopped cutscene's onComplete, Alarm 99 never comes) and room 1 was hidden when
Alarm 250 came. An engine without these tracks prints `BOOT FAIL timeline events`:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 300 tests/boot/fixture-timeline-events 'BOOT OK: timeline events'

`fixture-spawnpool/` has a spawn pool of four copies of a crate. The scene script takes them out with
`Scene.Spawn`, gives them back with `Scene.Despawn`, and prints `BOOT OK: spawn pools` when every
expectation held. Build it with `splashpack-cli build tests/boot/scene/spawnpool.scene -o <dir>` and
copy the three files:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-spawnpool 'BOOT OK: spawn pools'

`fixture-rooms/` has three rooms in a row without portals: the player's, one that starts hidden and
one behind it that is always drawn. A script checks what `Room.IsVisible` says of them, then shows the
hidden one with `Room.SetVisible` and prints `BOOT OK: rooms`. On the screen, the green crate is there
from the start and the red one only after that. Build it with
`splashpack-cli build tests/boot/scene/rooms.scene -o <dir>` and copy the three files:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-rooms 'BOOT OK: rooms'

`fixture-roomgap/` has two rooms either side of a floor that is in none, and a smaller room 20 m off.
A script puts the player on each floor in turn: on the middle one `Room.GetCurrent` must be nil, and
`onRoomChange` must have been told nil for it each time. Build it from
`tests/boot/scene/roomgap.scene` as the one above:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-roomgap 'BOOT OK: roomgap'

`fixture-terrain/` (splashpack v36) has a player on a 32 x 32 cell heightmap terrain with a slab over
it. A script puts the player down on eight spots of the ground and on the slab, moves the terrain and
does the eight again, and prints `BOOT OK: terrain` when the player stood on the grid's triangles
every time, within 5 cm. Build it with `splashpack-cli build tests/boot/scene/terrain.scene -o <dir>`
and copy the three files:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-terrain 'BOOT OK: terrain'

A fourth, `fixture-movie/`, plays `CLIP` with `Movie.Play`, then `TV` on a crate with
`Movie.PlayOn`, and prints `BOOT OK: movies`. Movies stream off the drive (over PCdrv, off a disc of movies in it, as SplashEdit's Play mounts), and
the engine finds `MOVIES/CLIP.STR` as a stream entry of the archive (raw Form 2 sectors, so its
audio stays interleaved). `authoring` writes no stream entries, so `mkdisc.py` leaves `.STR` files
out and CI does not boot this fixture; it gets a CI run once Redux's authoring tool encodes movies
itself. Booted on such a disc (`BOOT_DISC=1` boots the image with `-iso`), the check also greps
the engine's own count for each clip, so a player that runs and shows nothing fails it:

    grep -F 'Movie CLIP: shown 12 dropped 0' movie.log && grep -F 'Movie TV: ended, 58 of 58' movie.log

`boot-archive.sh` boots `fixture/` from the drive (`-iso`) and over PCdrv, and checks which way the
engine read it:

    tests/boot/boot-archive.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120

The two clips are not checked in; they come back once Redux's own encoder can write them. `CLIP.STR`
is STR v2, 160x112 at 15 fps, 12 frames, with stereo 4-bit XA at 37800 Hz; `TV.SBS` is 58 frames of
64x64, 1024 bytes each. Drop both into `fixture-movie/` to boot the fixture. The scene is `scene/movie.scene`, the boot scene with the crate on a
16-bit texture for `Movie.PlayOn`:

    build/cli/splashpack-cli export tests/boot/scene/movie.scene -o tests/boot/fixture-movie/scene_0.splashpack

`fetch-redux.sh` downloads the newest Linux dev build of pcsx-redux and unpacks the AppImage, so
no FUSE is needed. Any other `pcsx-redux` binary works as the first argument. `fetch-authoring.sh`
builds the `authoring` tool from a pinned pcsx-redux commit.

## Regenerating the fixture

`scene/` is the source: the courtyard example from splashedit-ng with the boot script attached to
one crate. The fixture is its export by `splashpack-cli`. Re-export it whenever the engine stops
reading the committed version (the job then fails with the engine's own version message):

    cmake -S <splashedit-ng> -B build -DSPLASHEDIT_BUILD_EDITOR=OFF
    cmake --build build --target splashpack-cli
    build/cli/splashpack-cli export tests/boot/scene/boot.scene -o tests/boot/fixture/scene_0.splashpack

    build/cli/splashpack-cli export tests/boot/scene/cutscene.scene -o tests/boot/fixture-cutscene/scene_0.splashpack

    build/cli/splashpack-cli export tests/boot/scene/luadebug.scene -o tests/boot/fixture-luadebug/scene_0.splashpack --lua-debug

`--lua-debug` keeps the line numbers and local names the debugger needs (Play does the same while
a project has breakpoints); `fixture-luadebug/luabp.txt` is written by hand.
    build/cli/splashpack-cli export tests/boot/scene/particles.scene -o tests/boot/fixture-particles/scene_0.splashpack

    build/cli/splashpack-cli export tests/boot/scene/agent.scene -o tests/boot/fixture-agents/scene_0.splashpack

    build/cli/splashpack-cli export tests/boot/scene/banks.scene -o tests/boot/fixture-banks/scene_0.splashpack
    python3 tests/boot/mkbanks.py tests/boot/fixture-banks

`mkbanks.py` writes the two sample banks of `fixture-banks/` (`PRE.SPB`, `SWAP.SPB`: one square-wave
clip each, 441 and 882 Hz) and puts `pre` on the scene's preload list; the script loads, plays,
unloads and reloads `swap`, checks that a clip of an unloaded bank plays nothing, then does it again
beside `fixture-music`'s song.

The particle tracks fixture needs a splashedit-ng with particle tracks; `build` stores its Lua
compiled. Copy its `scene_0.splashpack`, `scene_0.vram` and `scene_0.spu` into the fixture:

    build/cli/splashpack-cli build tests/boot/scene/cutscene-particles.scene -o <dir>

The timeline events fixture is built the same way with a splashedit-ng with room and Lua event
tracks:

    build/cli/splashpack-cli build tests/boot/scene/timeline-events.scene -o <dir>

`fixture-actions/` (splashpack v33) checks the player action table from Lua: the `Input.LSUP` to
`Input.RSRIGHT` and `PlayerAction` constants, the built-in bindings of a digital pad,
`Player.SetAction` with a list, one input and nil, `Player.ResetActions`, `Player.SetProperty` /
`GetProperty`, `Input.SetAnalogDeadZone`, and the turn speed (210.9375 deg/s), toggle sprint and
stick threshold (0.25) the scene carries. It needs a splashedit-ng that writes v33:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-actions 'BOOT OK: actions'
    build/cli/splashpack-cli export tests/boot/scene/actions.scene -o tests/boot/fixture-actions/scene_0.splashpack

The export writes `scene_0.vram` and `scene_0.spu` beside the `.splashpack`. Commit all three.

`fixture-axes/` plays position tracks that leave axes alone or whose keys are offsets from the
start: a crate that rises while the script sets its X, one that steps 1 m twice from wherever it is,
and a cutscene that moves the camera 2 m along Z only:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-axes 'BOOT OK: track axes'
    build/cli/splashpack-cli export tests/boot/scene/axes.scene -o tests/boot/fixture-axes/scene_0.splashpack

`fixture-memfull/` fills the heap with strings until nothing fits, then nests `string.gsub` calls,
the engine's largest stack frames. The heap stops `__stack_reserve` short of the top of RAM (see
the Makefile), so the script gets errors it can catch and its strings stay as written; without the
reserve the strings overwrite the stack and the engine crashes:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 300 tests/boot/fixture-memfull 'BOOT OK: memory full'
    build/cli/splashpack-cli export tests/boot/scene/memfull.scene -o tests/boot/fixture-memfull/scene_0.splashpack

`fixture-compact/` (splashpack v37) is a wall of 15 compact meshes (`src/mesh/compactmesh.hh`), red until its
script moves their UVs to the blue half of the texture. `compact_colours.lua` looks at the screen: the
blue wall must cover the pixels the red one did, without a hole. The scene is over the 128 KB of
triangles from which splashedit-ng writes compact meshes:

    BOOT_DOFILE=tests/boot/compact_colours.lua tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 180 tests/boot/fixture-compact 'BOOT OK: compact'
    build/cli/splashpack-cli build tests/boot/scene/compact.scene -o <dir>

`fixture-lod/` is one object with two versions (`src/mesh/lodmath.hh`), red near and blue from 10 m, gone from
20 m. Its script moves the camera, turns the object, moves it, then switches it off; `lod_colours.lua` looks at the
screen for the colours in that order, and for a version darkened by the object's own blob shadow:

    BOOT_DOFILE=tests/boot/lod_colours.lua tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 180 tests/boot/fixture-lod 'BOOT OK: levels of detail'
    build/cli/splashpack-cli build tests/boot/scene/lod.scene -o <dir>

`fixture-interact/` has one Interactable, exported with Circle, in range of the player.
`pad/interact_press.lua`, run by pcsx-redux beside the engine (`BOOT_DOFILE`), presses Circle and
Triangle in turn. The script checks, four presses each, that Circle uses it while
`PlayerAction.Interact` is unset, only Triangle does after
`Player.SetAction(PlayerAction.Interact, {Input.TRIANGLE})`, neither does after `nil`, and Circle
does again after `Player.ResetActions()`:

    BOOT_DOFILE=tests/boot/pad/interact_press.lua tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 180 tests/boot/fixture-interact 'BOOT OK: interact'
    build/cli/splashpack-cli export tests/boot/scene/interact.scene -o tests/boot/fixture-interact/scene_0.splashpack

`fixture-triggers/` has two Triggers around the player start, a third 4 m away and an Interactable in
range. Its script checks `Trigger.IsInside`, `GetInside`, `SetEnabled` (with and without the enter or
exit event) and `IsEnabled`, then `Interact.IsInside`, `Interact.GetTarget`, `onInteractEnter` and
`onInteractExit`, turning things off and on and moving the player to the third box, which turns itself
off when entered:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-triggers 'BOOT OK: triggers'
    build/cli/splashpack-cli export tests/boot/scene/triggers.scene -o tests/boot/fixture-triggers/scene_0.splashpack

`fixture-music/` has nugget's demo song as `SONG.XMP` and `SONG.SMP`. Its script starts it, loads the
scene again, and checks that the song played on through the load, that asking for it again does not
restart it, and that `Music.Stop` and a song that is not on the disc leave silence:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-music 'BOOT OK: music'
    build/cli/splashpack-cli export tests/boot/scene/music.scene -o tests/boot/fixture-music/scene_0.splashpack

`fixture-shapes/` stands the player by five Triggers and two Interactables and checks which have them
inside: a box and a cylinder of the same bounds at the corner, a cylinder and a sphere of the same bounds
above the head, a sphere at chest height, and an Interactable measured from its sides beside one
measured from its middle:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-shapes 'BOOT OK: shapes'
    build/cli/splashpack-cli export tests/boot/scene/shapes.scene -o tests/boot/fixture-shapes/scene_0.splashpack

`fixture-collisions/` has a shot, an enemy, a decoy, a crate and a ball. Its script moves them into each
other and checks which get `onCollision`, `onCollisionEnd` and `onCollideWithPlayer` and in which order:
by groups, by shape, when one is switched off and on again before the next check, when groups change
from Lua and when a shot switches itself off on two targets. Then `Collision.*`, and `onLeaveWalkable`
of the ball:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-collisions 'BOOT OK: collisions'
    build/cli/splashpack-cli export tests/boot/scene/collisions.scene -o tests/boot/fixture-collisions/scene_0.splashpack

`fixture-moveyaw/` turns the player to one side and walks it with `Player.SetMoveYaw`, as a third-person
camera script does. `pad/moveyaw_walk.lua` holds the buttons: against a wall, in a jump and a second
jump in the air, along the wall, and by the player's own facing after `Player.SetMoveYaw(nil)`. The
script checks where the player is, `GetMoveDirection`, `IsGrounded` and how high the jumps went:

    BOOT_DOFILE=tests/boot/pad/moveyaw_walk.lua tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 180 tests/boot/fixture-moveyaw 'BOOT OK: moveyaw'
    build/cli/splashpack-cli export tests/boot/scene/moveyaw.scene -o tests/boot/fixture-moveyaw/scene_0.splashpack

`fixture-speeds/` walks the player (`pad/speeds_walk.lua` holds Up) and an agent, both set to 1 m/s. That is
1.37 raw units a frame, so a pack with whole units alone would walk them at 0.73 m/s. Both must go 3 m in 3 s:

    BOOT_DOFILE=tests/boot/pad/speeds_walk.lua tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 180 tests/boot/fixture-speeds 'BOOT OK: speeds'
    build/cli/splashpack-cli export tests/boot/scene/speeds.scene -o tests/boot/fixture-speeds/scene_0.splashpack

`fixture-platform/` has a box with a platform collider on the floor. `pad/platform_jump.lua` walks the
player against it, jumps onto it, walks off its side, walks back against that side and jumps too short:

    BOOT_DOFILE=tests/boot/pad/platform_jump.lua tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 180 tests/boot/fixture-platform 'BOOT OK: platform'
    build/cli/splashpack-cli export tests/boot/scene/platform.scene -o tests/boot/fixture-platform/scene_0.splashpack

`fixture-storeys/` has a loft over a floor, with a platform on it and a walk-off zone at its right edge.
`pad/storeys_walk.lua` walks and jumps against the platform and the left edge, which must keep the player
on the loft though the floor below runs on past them, and then walks off the right edge:

    BOOT_DOFILE=tests/boot/pad/storeys_walk.lua tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 180 tests/boot/fixture-storeys 'BOOT OK: storeys'
    build/cli/splashpack-cli export tests/boot/scene/storeys.scene -o tests/boot/fixture-storeys/scene_0.splashpack

`fixture-arguments/` has a scene script that calls the Lua API with what a script can give it: whole
numbers, FixedPoints, nil and things that are not there:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-arguments 'BOOT OK: arguments'
    build/cli/splashpack-cli export tests/boot/scene/arguments.scene -o tests/boot/fixture-arguments/scene_0.splashpack

`fixture-sounds/` starts several sounds in one go, two in one line and 24 in a loop: each must get a
voice of its own and sound. Then the same beside a song, `fixture-music`'s, on the voices it leaves. Last,
sounds on voices stopped just before, at different points in time: a loop must play on past its end. It has
one tone (`scene/sounds/tone.wav`), as a loop and as a short sound:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-sounds 'BOOT OK: sounds'
    build/cli/splashpack-cli export tests/boot/scene/sounds.scene -o tests/boot/fixture-sounds/scene_0.splashpack

`fixture-playat/` plays sounds with a place in the scene (`Audio.PlayAt`): near to far, around the camera,
following objects and the player, back in a spawn pool, detached, stopped, beside `fixture-music`'s song.
Its clip `own` has distances of its own (`nearDistance`, `farDistance`), the others have the engine's.
`playat.lua` watches the SPU's registers from
the emulator and checks the left and right volume of each voice after every step:

    BOOT_DOFILE=tests/boot/playat.lua tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-playat 'BOOT OK: playat'
    build/cli/splashpack-cli export tests/boot/scene/playat.scene -o tests/boot/fixture-playat/scene_0.splashpack

`fixture-startsound/` has props whose clip plays from the start of the scene (`playOnStart`): one on a crate,
which the sound follows, one on an object without a mesh, at half volume, and one that does not loop and is
out of earshot, which must not play. `startsound.lua` reads the voices' volumes from the emulator:

    BOOT_DOFILE=tests/boot/startsound.lua tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-startsound 'BOOT OK: startsound'
    build/cli/splashpack-cli export tests/boot/scene/startsound.scene -o tests/boot/fixture-startsound/scene_0.splashpack

`fixture-uianim/` has UI images that play an animation of their sprite sheet: from the start, from a script,
and on a canvas that is hidden at first, where it waits. The script compares the cells with the time that has
gone by:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-uianim 'BOOT OK: uianim'
    build/cli/splashpack-cli export tests/boot/scene/uianim.scene -o tests/boot/fixture-uianim/scene_0.splashpack

`fixture-shadowholes/` has three cards with a silhouette shadow and holes in their texture, at 4, 8 and 16 bpp.
`shadowholes.lua` looks for the holes in the shadows on the screen; at 16 bpp there are none:

    BOOT_DOFILE=tests/boot/shadowholes.lua tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-shadowholes 'BOOT OK: shadow holes'
    build/cli/splashpack-cli export tests/boot/scene/shadowholes.scene -o tests/boot/fixture-shadowholes/scene_0.splashpack

`fixture-animframe/` reads and sets the frame of an animation, playing and paused, and looks at where the object
is and which of the timeline events fired:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-animframe 'BOOT OK: animframe'
    build/cli/splashpack-cli export tests/boot/scene/animframe.scene -o tests/boot/fixture-animframe/scene_0.splashpack

`fixture-ride/` has a platform that follows a path, up and then to the left. The pad driver walks the player
onto it. The player has to stay where it stands on it, and to fall when the platform is switched off:

    BOOT_DOFILE=tests/boot/pad/ride_walk.lua tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-ride 'BOOT OK: ride'
    build/cli/splashpack-cli export tests/boot/scene/ride.scene -o tests/boot/fixture-ride/scene_0.splashpack

`fixture-textalign/` has texts at the left, the centre and the right of their rects, in the system font and
in one whose glyphs are blocks. `textalign_look.lua` measures them on the screen before and after the
script makes them longer:

    BOOT_DOFILE=tests/boot/textalign_look.lua tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-textalign 'BOOT OK: text alignment'
    build/cli/splashpack-cli build tests/boot/scene/textalign.scene -o <dir>

`fixture-loadinglanguage/` goes back and forth between two scenes with a loading screen, each time in the
next language. `loadinglanguage_look.lua` measures the texts on each loading screen: they have a length of
their own in every language, and one language has none and shows the default's:

    BOOT_DOFILE=tests/boot/loadinglanguage_look.lua tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-loadinglanguage 'BOOT OK: loading language'
    tests/boot/scene/mkloadinglanguage.py build/cli/splashpack-cli tests/boot/fixture-loadinglanguage

`fixture-loadinganim/` has a loading screen with two Images that play an animation. `loadinganim_look.lua`
watches them go through its colours while the scene is read. They move only during reads of a drive:

    BOOT_DISC=1 BOOT_DOFILE=tests/boot/loadinganim_look.lua tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-loadinganim 'BOOT OK: loading animation'
    tests/boot/scene/mkloadinganim.py build/cli/splashpack-cli tests/boot/fixture-loadinganim

`silentdrive.lua` keeps the CD drive's interrupt away. Any fixture has to start over PCdrv with it, 15 seconds
later than usual:

    BOOT_DOFILE=tests/boot/silentdrive.lua tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-arguments 'BOOT OK'

`fixture-oddtexels/` shows the cells of a sheet, 13 texels wide, as UI images and as sprites, flipped and not.
`oddtexels_look.lua` checks every pixel. A rectangle from an odd texel shows wrong ones on a console, and so
does pcsx-redux since 2026-12-22 (src/render/texrect.hh):

    BOOT_DOFILE=tests/boot/oddtexels_look.lua tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-oddtexels 'BOOT OK: odd texels'
    tests/boot/scene/mkoddtexels.py build/cli/splashpack-cli tests/boot/fixture-oddtexels

`fixture-uitriangle/` has a canvas of Triangle elements: flat, gouraud, textured, half-blended, one off
the screen's left edge and one hidden. Its script checks their type (5), rect, colour and visibility,
that a stretched box keeps its size when UI.SetPosition moves it,
then plays a cutscene whose UI Position, UI Color and UI Element Visible tracks move one, recolour it
and show the hidden one. An engine without the type fails on the position of the one off the screen:

    tests/boot/boot.sh <pcsx-redux> <openbios.bin> psxsplash.ps-exe <authoring> 120 tests/boot/fixture-uitriangle 'BOOT OK: ui triangle'
    build/cli/splashpack-cli export tests/boot/scene/uitriangle.scene -o tests/boot/fixture-uitriangle/scene_0.splashpack
