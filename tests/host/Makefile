# Host test harness for the networking stack.
#
# Compiles the REAL engine sources (netlink.cpp and the pure protocol headers)
# with the host compiler against a mock transport — no MIPS toolchain, no
# emulator, no PlayStation. See README.md for the MSVC path on Windows.
#
#   make          build + run the unit tests
#   make vectors  regenerate the cross-language frame corpus
#   make clean

CXX      ?= g++
SRC_DIR  := ../../src
VEC_DIR  := ../vectors
BUILD    := build

# -I. puts compat.hh and the test headers ahead of the engine sources.
CXXFLAGS ?= -std=c++20 -O1 -g -Wall -Wextra -Wno-unused-parameter -I. -I$(SRC_DIR)

# The engine sources with logic worth compiling here; everything else the tests
# touch is header-only (netprotocol.hh, ringbuffer.hh, inettransport.hh).
# spritemath.cpp is split out of spritesystem.cpp precisely so it carries no
# psyqo dependency and can be built natively.
NET_SRCS    := $(SRC_DIR)/net/netlink.cpp
SPRITE_SRCS := $(SRC_DIR)/sprites/spritemath.cpp
TILE_SRCS   := $(SRC_DIR)/sprites/tilemath.cpp
LIGHT_SRCS  := $(SRC_DIR)/math/lightmath.cpp isqrt_host.cpp
STREAM_SRCS := $(SRC_DIR)/storage/streamplanner.cpp
SKIN_SRCS   := $(SRC_DIR)/mesh/skinpose.cpp isqrt_host.cpp
INTERP_SRCS := $(SRC_DIR)/cutscene/interpolation.cpp
SRT_SRCS    := $(SRC_DIR)/movie/srt.cpp
SCREEN_SRCS := $(SRC_DIR)/core/screenmode.cpp
BG_SRCS     := $(SRC_DIR)/sprites/backgroundmath.cpp

TEST_BIN   := $(BUILD)/netlink_tests
SPRITE_BIN := $(BUILD)/sprite_tests
TILE_BIN   := $(BUILD)/tile_tests
LIGHT_BIN  := $(BUILD)/light_tests
STREAM_BIN := $(BUILD)/stream_tests
SCREEN_BIN := $(BUILD)/screenmode_tests
BG_BIN     := $(BUILD)/background_tests
PERFMAP_BIN := $(BUILD)/perfmap_tests
FADE_BIN   := $(BUILD)/fade_tests
SHADOW_BIN := $(BUILD)/shadow_tests
SHINE_BIN  := $(BUILD)/shine_tests
FACING_BIN := $(BUILD)/facing_tests
JUMP_BIN   := $(BUILD)/jump_tests
SKIN_BIN   := $(BUILD)/skinpose_tests
CAMROT_BIN := $(BUILD)/camrot_tests
ROOMHIDE_BIN := $(BUILD)/roomhide_tests
LOD_BIN    := $(BUILD)/lod_tests
BLEND_BIN  := $(BUILD)/uiblend_tests
TEXTRI_BIN := $(BUILD)/uitextri_tests
TRIANGLE_BIN := $(BUILD)/uitriangle_tests
BVH_BIN := $(BUILD)/bvh_tests
UILAYOUT_BIN := $(BUILD)/uilayout_tests
SRT_BIN    := $(BUILD)/srt_tests
PCNET_BIN  := $(BUILD)/pcdrvsocket_tests
LUADEBUG_BIN := $(BUILD)/luadebug_tests
PALCYCLE_BIN := $(BUILD)/palcycle_tests
INPUT_BIN  := $(BUILD)/input_tests
SCREENFX_BIN := $(BUILD)/screenfx_tests
DECAL_BIN  := $(BUILD)/decal_tests
REVERB_BIN := $(BUILD)/reverb_tests
BANK_BIN   := $(BUILD)/soundbank_tests
PARTICLE_BIN := $(BUILD)/particle_tests
PEVENT_BIN := $(BUILD)/particleevent_tests
CMDKEYS_BIN := $(BUILD)/commandkeys_tests
SPAWNPOOL_BIN := $(BUILD)/spawnpool_tests
TERRAIN_BIN := $(BUILD)/terrain_tests
CDDA_BIN   := $(BUILD)/cdda_tests
MOVE_BIN   := $(BUILD)/move_tests
ACTIONS_BIN := $(BUILD)/playeractions_tests
NAVMATH_BIN := $(BUILD)/navmath_tests
AGENT_BIN  := $(BUILD)/agent_tests
INTERACT_BIN := $(BUILD)/interact_tests
SOUND_BIN  := $(BUILD)/sound_tests
PLATFORM_BIN := $(BUILD)/platform_tests
HITBOX_BIN := $(BUILD)/hitbox_tests
GEN_BIN    := $(BUILD)/gen_vectors

.PHONY: all test vectors clean

all: test

$(BUILD):
	mkdir -p $(BUILD)

$(TEST_BIN): test_netlink.cpp mocktransport.hh testing.hh compat.hh $(NET_SRCS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_netlink.cpp $(NET_SRCS)

$(SPRITE_BIN): test_sprite.cpp testing.hh compat.hh $(SPRITE_SRCS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_sprite.cpp $(SPRITE_SRCS)

$(TILE_BIN): test_tile.cpp testing.hh compat.hh $(TILE_SRCS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_tile.cpp $(TILE_SRCS)

$(LIGHT_BIN): test_light.cpp testing.hh compat.hh $(LIGHT_SRCS) $(SRC_DIR)/math/lightmath.hh $(SRC_DIR)/render/lightcache.hh $(SRC_DIR)/mesh/vertexnormal.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_light.cpp $(LIGHT_SRCS)

$(STREAM_BIN): test_stream.cpp testing.hh compat.hh $(STREAM_SRCS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_stream.cpp $(STREAM_SRCS)

$(SCREEN_BIN): test_screenmode.cpp testing.hh compat.hh $(SCREEN_SRCS) $(SRC_DIR)/core/screenmode.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_screenmode.cpp $(SCREEN_SRCS)

$(BG_BIN): test_background.cpp testing.hh compat.hh $(BG_SRCS) $(SRC_DIR)/sprites/backgroundmath.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_background.cpp $(BG_SRCS)

$(PERFMAP_BIN): test_perfmap.cpp testing.hh compat.hh $(SRC_DIR)/debug/perfmap.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_perfmap.cpp
$(FADE_BIN): test_fade.cpp testing.hh compat.hh $(SRC_DIR)/effects/fade.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_fade.cpp
$(FACING_BIN): test_facing.cpp testing.hh compat.hh $(SRC_DIR)/render/facing.hh isqrt_host.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_facing.cpp isqrt_host.cpp

$(SHADOW_BIN): test_shadow.cpp testing.hh compat.hh $(SRC_DIR)/effects/shadowmath.hh $(SRC_DIR)/effects/flatclip.hh $(SRC_DIR)/render/otdepth.hh $(SRC_DIR)/scene/splashpackversion.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_shadow.cpp
$(DECAL_BIN): test_decal.cpp testing.hh compat.hh $(SRC_DIR)/render/otdepth.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_decal.cpp
# shinemath.hh is header-only.
$(SHINE_BIN): test_shine.cpp testing.hh compat.hh $(SRC_DIR)/render/shinemath.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_shine.cpp
# jumpmath.hh is header-only.
$(JUMP_BIN): test_jump.cpp testing.hh compat.hh $(SRC_DIR)/world/jumpmath.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_jump.cpp
# skinpose.cpp is split out of skinmesh.cpp so it carries no psyqo dependency.
$(SKIN_BIN): test_skinpose.cpp testing.hh compat.hh $(SKIN_SRCS) $(SRC_DIR)/mesh/skinpose.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_skinpose.cpp $(SKIN_SRCS)
# uiblend.hh is header-only.
$(BLEND_BIN): test_uiblend.cpp testing.hh compat.hh $(SRC_DIR)/ui/uiblend.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_uiblend.cpp
# uitextri.hh is header-only.
$(TEXTRI_BIN): test_uitextri.cpp testing.hh compat.hh $(SRC_DIR)/ui/uitextri.hh $(SRC_DIR)/ui/uiblend.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_uitextri.cpp
# uitriangle.hh and uitriangledraw.hh are header-only.
$(TRIANGLE_BIN): test_uitriangle.cpp testing.hh compat.hh $(SRC_DIR)/ui/uitriangle.hh $(SRC_DIR)/ui/uitriangledraw.hh $(SRC_DIR)/ui/uiblend.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_uitriangle.cpp
$(BVH_BIN): test_bvh.cpp testing.hh compat.hh $(SRC_DIR)/world/bvh.cpp $(SRC_DIR)/world/bvh.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_bvh.cpp $(SRC_DIR)/world/bvh.cpp
# uilayout.hh is header-only.
$(UILAYOUT_BIN): test_uilayout.cpp testing.hh compat.hh $(SRC_DIR)/ui/uilayout.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_uilayout.cpp
# luadebugmath.hh is header-only.
$(LUADEBUG_BIN): test_luadebug.cpp testing.hh compat.hh $(SRC_DIR)/debug/luadebugmath.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_luadebug.cpp
# inputmap.hh is header-only.
$(INPUT_BIN): test_input.cpp testing.hh compat.hh $(SRC_DIR)/input/inputmap.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_input.cpp

# palettecycle.hh is header-only.
$(PALCYCLE_BIN): test_palcycle.cpp testing.hh compat.hh $(SRC_DIR)/effects/palettecycle.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_palcycle.cpp
# screenfxmath.hh is header-only.
$(SCREENFX_BIN): test_screenfx.cpp testing.hh compat.hh $(SRC_DIR)/effects/screenfxmath.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_screenfx.cpp
# reverb.hh is header-only for everything tested here (reverb.cpp is the SPU side).
# soundbank.hh is header-only (audiomanager.cpp does the uploads).
$(BANK_BIN): test_soundbank.cpp testing.hh compat.hh $(SRC_DIR)/audio/soundbank.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_soundbank.cpp

$(REVERB_BIN): test_reverb.cpp testing.hh compat.hh $(SRC_DIR)/audio/reverb.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_reverb.cpp

# cddastate.hh is header-only (musicmanager.cpp is the drive side).
$(CDDA_BIN): test_cdda.cpp testing.hh compat.hh $(SRC_DIR)/audio/cddastate.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_cdda.cpp

$(MOVE_BIN): test_move.cpp testing.hh $(SRC_DIR)/world/movemath.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_move.cpp

$(ACTIONS_BIN): test_playeractions.cpp testing.hh $(SRC_DIR)/world/playeractions.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_playeractions.cpp

$(NAVMATH_BIN): test_navmath.cpp testing.hh $(SRC_DIR)/world/navmath.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_navmath.cpp

$(AGENT_BIN): test_agent.cpp testing.hh $(SRC_DIR)/world/agentmath.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_agent.cpp

$(INTERACT_BIN): test_interact.cpp testing.hh $(SRC_DIR)/scene/interactmath.hh $(SRC_DIR)/world/triggershape.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_interact.cpp

$(SOUND_BIN): test_sound.cpp testing.hh $(SRC_DIR)/audio/soundmath.hh isqrt_host.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_sound.cpp isqrt_host.cpp

$(PLATFORM_BIN): test_platform.cpp testing.hh $(SRC_DIR)/world/movingplatform.hh $(SRC_DIR)/world/platformmath.hh $(SRC_DIR)/world/navmath.hh isqrt_host.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_platform.cpp isqrt_host.cpp
$(HITBOX_BIN): test_hitbox.cpp testing.hh $(SRC_DIR)/world/hitbox.hh $(SRC_DIR)/world/triggershape.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_hitbox.cpp

# particlemath.hh is header-only.
$(PARTICLE_BIN): test_particle.cpp testing.hh compat.hh $(SRC_DIR)/effects/particlemath.hh $(SRC_DIR)/scene/splashpackversion.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_particle.cpp

# particleevent.hh is header-only.
$(PEVENT_BIN): test_particleevent.cpp testing.hh $(SRC_DIR)/cutscene/particleevent.hh $(SRC_DIR)/cutscene/commandkeys.hh $(SRC_DIR)/cutscene/keyframe.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_particleevent.cpp

# commandkeys.hh is header-only.
$(CMDKEYS_BIN): test_commandkeys.cpp testing.hh $(SRC_DIR)/cutscene/commandkeys.hh $(SRC_DIR)/cutscene/keyframe.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_commandkeys.cpp

# terrain.cpp carries no psyqo dependency.
$(TERRAIN_BIN): test_terrain.cpp testing.hh compat.hh $(SRC_DIR)/mesh/terrain.cpp $(SRC_DIR)/mesh/terrain.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_terrain.cpp $(SRC_DIR)/mesh/terrain.cpp

# spawnpool.cpp carries no psyqo dependency.
$(SPAWNPOOL_BIN): test_spawnpool.cpp testing.hh compat.hh $(SRC_DIR)/scene/spawnpool.cpp $(SRC_DIR)/scene/spawnpool.hh $(SRC_DIR)/scene/splashpackversion.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_spawnpool.cpp $(SRC_DIR)/scene/spawnpool.cpp

$(PCNET_BIN): test_pcdrvsocket.cpp mocktransport.hh testing.hh compat.hh $(NET_SRCS) $(SRC_DIR)/net/pcdrvsocket.cpp $(SRC_DIR)/net/pcdrvsocket.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_pcdrvsocket.cpp $(SRC_DIR)/net/pcdrvsocket.cpp $(NET_SRCS)

$(SRT_BIN): test_srt.cpp testing.hh compat.hh $(SRT_SRCS) $(SRC_DIR)/movie/srt.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_srt.cpp $(SRT_SRCS)

# interpolation.cpp needs only keyframe.hh, so the cutscene blends build natively.
$(CAMROT_BIN): test_camrot.cpp testing.hh compat.hh $(INTERP_SRCS) $(SRC_DIR)/cutscene/interpolation.hh $(SRC_DIR)/cutscene/keyframe.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_camrot.cpp $(INTERP_SRCS)

# roommath.hh is header-only and psyqo-free.
$(LOD_BIN): test_lod.cpp testing.hh compat.hh $(SRC_DIR)/mesh/lodmath.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_lod.cpp

$(ROOMHIDE_BIN): test_roomhide.cpp testing.hh compat.hh $(SRC_DIR)/render/roommath.hh | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_roomhide.cpp

$(GEN_BIN): gen_vectors.cpp mocktransport.hh compat.hh $(NET_SRCS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ gen_vectors.cpp $(NET_SRCS)

test: $(TEST_BIN) $(SPRITE_BIN) $(TILE_BIN) $(LIGHT_BIN) $(STREAM_BIN) $(SCREEN_BIN) $(BG_BIN) $(PERFMAP_BIN) $(FADE_BIN) $(JUMP_BIN) $(FACING_BIN) $(SHADOW_BIN) $(SHINE_BIN) $(REVERB_BIN) $(BANK_BIN) $(DECAL_BIN) $(SCREENFX_BIN) $(INPUT_BIN) $(PALCYCLE_BIN) $(PARTICLE_BIN) $(PEVENT_BIN) $(CMDKEYS_BIN) $(SPAWNPOOL_BIN) $(TERRAIN_BIN) $(LUADEBUG_BIN) $(PCNET_BIN) $(SRT_BIN) $(BLEND_BIN) $(TEXTRI_BIN) $(TRIANGLE_BIN) $(UILAYOUT_BIN) $(BVH_BIN) $(SKIN_BIN) $(CDDA_BIN) $(MOVE_BIN) $(ACTIONS_BIN) $(NAVMATH_BIN) $(CAMROT_BIN) $(ROOMHIDE_BIN) $(INTERACT_BIN) $(SOUND_BIN) $(PLATFORM_BIN) $(HITBOX_BIN) $(AGENT_BIN) $(LOD_BIN)
	@echo "== netlink =="
	@$(TEST_BIN)
	@echo "== pcdrvsocket =="
	@$(PCNET_BIN)
	@echo "== sprite =="
	@$(SPRITE_BIN)
	@echo "== tile =="
	@$(TILE_BIN)
	@echo "== light =="
	@$(LIGHT_BIN)
	@echo "== stream =="
	@$(STREAM_BIN)
	@echo "== screenmode =="
	@$(SCREEN_BIN)
	@echo "== background =="
	@$(BG_BIN)
	@echo "== perfmap =="
	@$(PERFMAP_BIN)
	@echo "== fade =="
	@$(FADE_BIN)
	@echo "== facing =="
	@$(FACING_BIN)
	@echo "== shadow =="
	@$(SHADOW_BIN)
	@echo "== shine =="
	@$(SHINE_BIN)
	@echo "== jump =="
	@$(JUMP_BIN)
	@echo "== uiblend =="
	@$(BLEND_BIN)
	@echo "== srt =="
	@$(SRT_BIN)
	@echo "== luadebug =="
	@$(LUADEBUG_BIN)
	@echo "== palcycle =="
	@$(PALCYCLE_BIN)
	@echo "== input =="
	@$(INPUT_BIN)
	@echo "== screenfx =="
	@$(SCREENFX_BIN)
	@echo "== decal =="
	@$(DECAL_BIN)
	@echo "== reverb =="
	@$(REVERB_BIN)
	@echo "== soundbank =="
	@$(BANK_BIN)
	@echo "== particle =="
	@$(PARTICLE_BIN)
	@echo "== particleevent =="
	@$(PEVENT_BIN)
	@echo "== commandkeys =="
	@$(CMDKEYS_BIN)
	@echo "== spawnpool =="
	@$(SPAWNPOOL_BIN)
	@echo "== terrain =="
	@$(TERRAIN_BIN)
	@echo "== uitextri =="
	@$(TEXTRI_BIN)
	@echo "== uitriangle =="
	@$(TRIANGLE_BIN)
	@echo "== uilayout =="
	@$(UILAYOUT_BIN)
	@echo "== bvh =="
	@$(BVH_BIN)
	@echo "== skinpose =="
	@$(SKIN_BIN)
	@echo "== cdda =="
	@$(CDDA_BIN)
	@$(MOVE_BIN)
	@echo "== playeractions =="
	@$(ACTIONS_BIN)
	@$(NAVMATH_BIN)
	@echo "== camrot =="
	@$(CAMROT_BIN)
	@echo "== lod =="
	@$(LOD_BIN)
	@echo "== roomhide =="
	@$(ROOMHIDE_BIN)
	@echo "== interact =="
	@$(INTERACT_BIN)
	@echo "== sound =="
	@$(SOUND_BIN)
	@echo "== platform =="
	@$(PLATFORM_BIN)
	@echo "== hitbox =="
	@$(HITBOX_BIN)
	@echo "== agent =="
	@$(AGENT_BIN)

vectors: $(GEN_BIN)
	@mkdir -p $(VEC_DIR)
	@$(GEN_BIN) $(VEC_DIR)

clean:
	rm -rf $(BUILD)
