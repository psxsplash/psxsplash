TARGET = psxsplash
TYPE = ps-exe

SRCS = \
src/main.cpp \
src/render/renderer.cpp \
src/render/triangles.cpp \
src/render/clip.cpp \
src/render/fog.cpp \
src/render/rooms.cpp \
src/effects/palettecycler.cpp \
src/effects/screenfx.cpp \
src/scene/splashpack.cpp \
src/scene/camera.cpp \
src/core/screenmode.cpp \
src/world/worldcollision.cpp \
src/world/navregion.cpp \
src/core/usedfeatures.cpp \
src/math/random.cpp\
src/lua/luautility.cpp\
src/lua/lua.cpp \
src/luaapi/luaapi.cpp \
src/luaapi/helpers.cpp \
src/luaapi/actor.cpp \
src/luaapi/entity.cpp \
src/luaapi/vec3.cpp \
src/luaapi/input.cpp \
src/luaapi/camera.cpp \
src/luaapi/audio.cpp \
src/luaapi/debug.cpp \
src/luaapi/math.cpp \
src/luaapi/scene.cpp \
src/luaapi/persist.cpp \
src/luaapi/interact.cpp \
src/luaapi/player.cpp \
src/math/isqrt.cpp \
src/debug/luadebug.cpp \
src/scene/scenemanager.cpp \
src/scene/sceneinit.cpp \
src/scene/sceneload.cpp \
src/scene/sceneevents.cpp \
src/scene/sceneperfmap.cpp \
src/storage/fileloader.cpp \
src/audio/audiomanager.cpp \
src/audio/reverb.cpp \
src/input/controls.cpp \
src/debug/profiler.cpp \
src/world/bvh.cpp \
src/debug/memoverlay.cpp \
src/scene/spawnpool.cpp \
src/audio/musicmanager.cpp \
src/core/psexetag.cpp

# FEATURES     → Engine subsystems to compile in (see src/features.hh), space or
#                comma separated. Unset builds all of them. SplashEdit passes
#                the set the exported scenes use, e.g. FEATURES=ui,collision,nav.
#                FEATURES= or FEATURES=none builds the smallest engine.
ALL_FEATURES = bootlogo net ui sprites skin cutscene lights streaming memcard nav agents collision shadows backgrounds shine particles movie music terrain
ifeq ($(origin FEATURES),undefined)
FEATURES := $(ALL_FEATURES)
endif
comma := ,
override FEATURES := $(filter-out none,$(subst $(comma), ,$(FEATURES)))
ifneq ($(filter-out $(ALL_FEATURES),$(FEATURES)),)
$(error Unknown FEATURES: $(filter-out $(ALL_FEATURES),$(FEATURES)). Known: $(ALL_FEATURES))
endif
# Agents path along nav regions.
ifneq ($(filter agents,$(FEATURES)),)
override FEATURES += nav
endif
ifneq ($(filter particles,$(FEATURES)),)
override FEATURES += sprites
endif

FEATURE_SRCS_bootlogo = src/ui/bootlogo.cpp
FEATURE_SRCS_agents = src/scene/sceneagents.cpp src/luaapi/agent.cpp
FEATURE_SRCS_net = src/net/sio1.cpp src/net/pcdrvsocket.cpp src/net/netlink.cpp src/net/nettest.cpp src/net/networkmanager.cpp src/lua/luatableserializer.cpp src/luaapi/net.cpp
FEATURE_SRCS_ui = src/ui/uisystem.cpp src/ui/uirender.cpp src/ui/uianim.cpp src/ui/loadingscreen.cpp src/luaapi/ui.cpp
FEATURE_SRCS_sprites = src/sprites/spritesystem.cpp src/sprites/spritemath.cpp src/sprites/tilesystem.cpp src/sprites/tilemath.cpp src/luaapi/sprite.cpp src/luaapi/tile.cpp
FEATURE_SRCS_skin = src/mesh/skinmesh.cpp src/mesh/skinpose.cpp src/render/skinned.cpp src/luaapi/skinnedanim.cpp
FEATURE_SRCS_cutscene = src/cutscene/cutscene.cpp src/cutscene/interpolation.cpp src/cutscene/animation.cpp src/luaapi/cutscene.cpp
FEATURE_SRCS_lights = src/math/lightmath.cpp src/render/lights.cpp src/luaapi/light.cpp
FEATURE_SRCS_streaming = src/storage/streamreader.cpp src/storage/streamselftest.cpp src/storage/worldstreamer.cpp src/storage/streamplanner.cpp
FEATURE_SRCS_memcard = src/storage/memorycardmanager.cpp src/lua/luatableserializer.cpp src/luaapi/memcard.cpp
FEATURE_SRCS_collision = src/world/collision.cpp src/luaapi/collision.cpp
FEATURE_SRCS_shadows = src/effects/shadowrender.cpp
FEATURE_SRCS_shine = src/render/shine.cpp
FEATURE_SRCS_terrain = src/mesh/terrain.cpp src/mesh/terrainrender.cpp
FEATURE_SRCS_movie = src/movie/movieplayer.cpp src/movie/movietexture.cpp src/movie/srt.cpp src/scene/scenemovie.cpp src/luaapi/movie.cpp
FEATURE_SRCS_backgrounds = src/sprites/backgroundsystem.cpp src/sprites/backgroundmath.cpp src/luaapi/background.cpp
FEATURE_SRCS_particles = src/effects/particlesystem.cpp src/luaapi/particles.cpp
FEATURE_SRCS_music = src/audio/songplayer.cpp third_party/nugget/players/xmplayer/xmplayer.c src/luaapi/music.cpp

SRCS += $(sort $(foreach f,$(FEATURES),$(FEATURE_SRCS_$(f))))

feature_uc = $(subst a,A,$(subst b,B,$(subst c,C,$(subst d,D,$(subst e,E,$(subst g,G,$(subst h,H,$(subst i,I,$(subst k,K,$(subst l,L,$(subst m,M,$(subst n,N,$(subst o,O,$(subst p,P,$(subst r,R,$(subst s,S,$(subst t,T,$(subst u,U,$(subst v,V,$(subst w,W,$(1)))))))))))))))))))))
CPPFLAGS += $(foreach f,$(ALL_FEATURES),-DPSXSPLASH_FEATURE_$(call feature_uc,$(f))=$(if $(filter $(f),$(FEATURES)),1,0))

# Files come from one psyqo-paths archive in a Redux `authoring` image
# (tools/mkdisc.py), read from the drive, or over PCdrv as psxsplash.bin when
# there is no disc (src/storage/fileloader_archive.hh).

# MEMOVERLAY=1  → Enable runtime heap/RAM usage overlay
ifeq ($(MEMOVERLAY),1)
CPPFLAGS += -DPSXSPLASH_MEMOVERLAY
endif

# FPSOVERLAY=1  → Enable runtime FPS overlay
ifeq ($(FPSOVERLAY), 1)
CPPFLAGS += -DPSXSPLASH_FPSOVERLAY
endif

# ROOMDEBUG=1  → Enable room topology debug overlay
ifeq ($(ROOMDEBUG),1)
CPPFLAGS += -DPSXSPLASH_ROOM_DEBUG
endif

# PROFILER=1  → Enable per-frame profiler overlay + PCSX variable export
ifeq ($(PROFILER),1)
CPPFLAGS += -DPSXSPLASH_PROFILER
endif

# SIO1ECHO=1  → Build the raw SIO1 link self-test in place of the game loop.
#               Run two instances linked over SIO1 (emulator: one as the SIO1
#               TCP server, the other as client) and watch RX/TX counters climb.
ifeq ($(SIO1ECHO),1)
ifeq ($(filter net,$(FEATURES)),)
$(error SIO1ECHO=1 needs the net feature)
endif
CPPFLAGS += -DPSXSPLASH_SIO1_ECHO
endif

# NETTEST=1   → Build the in-RAM NetLink protocol self-test in place of the game
#               loop. Runs on a single instance (no link needed); shows PASS/FAIL.
ifeq ($(NETTEST),1)
ifeq ($(filter net,$(FEATURES)),)
$(error NETTEST=1 needs the net feature)
endif
CPPFLAGS += -DPSXSPLASH_NETTEST
endif

# STREAMTEST=1 → Stream the scene's splashpack back during gameplay forever and
#                checksum every chunk (gameplay CD read stress test).
ifeq ($(STREAMTEST),1)
ifeq ($(filter streaming,$(FEATURES)),)
$(error STREAMTEST=1 needs the streaming feature)
endif
CPPFLAGS += -DPSXSPLASH_STREAM_SELFTEST
endif

# STREAMLOG=1  → Print streamed-world region attach/detach events.
ifeq ($(STREAMLOG),1)
CPPFLAGS += -DPSXSPLASH_STREAM_LOG
endif

ifdef OT_SIZE
CPPFLAGS += -DOT_SIZE=$(OT_SIZE)
endif
ifdef BUMP_SIZE
CPPFLAGS += -DBUMP_SIZE=$(BUMP_SIZE)
endif

include third_party/nugget/psyqo-lua/psyqo-lua.mk
# The archive manager, its decompressors and the movie player.
include third_party/nugget/psyqo-paths/psyqo-paths.mk
# psyqo-paths calls into libpsyqo, so it has to come first on the link line.
LIBRARIES := $(filter %libpsyqo-paths.a,$(LIBRARIES)) $(filter-out %libpsyqo-paths.a,$(LIBRARIES))
# common.mk read the link rule's prerequisites when psyqo-lua.mk pulled it in,
# before this library was on the list, so name it as one here.
$(BINDIR)$(TARGET).elf: $(PSYQOPATHSDIR)libpsyqo-paths.a
include third_party/nugget/psyqo/psyqo.mk

# The renderer's per-triangle code runs faster at -O2 than at -Os on a real
# PS1 (about 15% less render time on a courtyard walk), for 13 KB of code.
$(patsubst %.cpp,%.o,$(filter src/render/%,$(SRCS))): CPPFLAGS += -O2

# Redirect Lua's allocator through our OOM-guarded wrapper
LDFLAGS := $(subst luaI_realloc=libc_realloc,luaI_realloc=lua_oom_realloc,$(LDFLAGS))

# The top of RAM the heap leaves to the stack, 32 KB: a full heap then fails an
# allocation instead of overwriting live stack frames. Scenes use 4 to 12 KB of
# it; each nested string.gsub, string.format or table.concat takes 4 KB more.
# Keep it the same in xmake.lua and in SplashEdit's kEngineStackReserve.
LDFLAGS += -Wl,--defsym=__stack_reserve=0x8000

# The boot logo and some features are one piece of the image each, which goes to
# the heap after the logo played, and when a game doesn't use them.
LDFLAGS += -Wl,-T,src/core/reclaim.ld
$(BINDIR)$(TARGET).elf: src/core/reclaim.ld
# Keeps the relocations in the .elf, for tests/reclaim-sections.py.
LDFLAGS += -Wl,-q

# NOPARSER=1  → Use precompiled bytecode, strip Lua parser from runtime (~25KB savings)
ifeq ($(NOPARSER),1)
LIBRARIES := $(subst liblua.a,liblua-noparser.a,$(LIBRARIES))
endif

# make does not see a changed -D, so a build with different FEATURES (or any
# option above) would relink objects compiled for the old set. Every object
# depends on a stamp holding the flags, rewritten only when they change.
BUILD_FLAGS_STAMP = .build-flags
BUILD_FLAGS := $(strip $(CPPFLAGS))
-include $(BUILD_FLAGS_STAMP)
ifeq ($(filter clean,$(MAKECMDGOALS)),)
ifneq ($(BUILT_WITH_FLAGS),$(BUILD_FLAGS))
$(file >$(BUILD_FLAGS_STAMP),BUILT_WITH_FLAGS := $(BUILD_FLAGS))
endif
endif
$(OBJS): $(BUILD_FLAGS_STAMP)
$(BUILD_FLAGS_STAMP):
	$(file >$@,BUILT_WITH_FLAGS := $(BUILD_FLAGS))

ALL_FEATURE_OBJS = $(addsuffix .o,$(basename $(foreach f,$(ALL_FEATURES),$(FEATURE_SRCS_$(f)))))
clean::
	rm -f $(ALL_FEATURE_OBJS) $(patsubst %.o,%.dep,$(ALL_FEATURE_OBJS)) $(BUILD_FLAGS_STAMP)
