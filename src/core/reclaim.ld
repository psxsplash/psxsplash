/*
    Parts of the image that go to the heap: the boot logo once it has played, and
    the features a game doesn't use (usedfeatures.hh). Each is one section, and
    they are freed from the last to the first, so their order here is the one in
    usedfeatures.cpp.

    Nothing in one may be needed by the rest of the engine. The inline functions
    that several files share are therefore taken out first, and what is not named
    with psxsplash's namespace, such as psyqo's inline functions, stays where it
    was. String literals do too: the linker shares equal ones between files.
    tests/reclaim-sections.py checks it all.
*/
SECTIONS {
    .shared_inline : {
        *(.rodata.str* .rodata.*.str1.*)
        *(.text._Z*5psyqo11CDRomDevice10ActionBase* .text._ZNK9psxsplash12SceneManager12isValidActor* .text._ZNK9psxsplash12SceneManager18getActorGameObject*
          .text._ZNK9psxsplash12SceneManager16getActorPosition* .text._ZNK9psxsplash12SceneManager16getActorRotation*
          .text._ZNK9psxsplash12SceneManager17getActorNavRegion* .text._ZNK9psxsplash12SceneManager18getNavRegionCenter*
          .text._ZNK9psxsplash12SceneManager23findActorPathToPosition* .text._ZNK9psxsplash12SceneManager9findAgent*
          .text._ZN9psxsplash12SceneManager9findAgent* .text._ZN9psxsplash12SceneManager9stopActor*
          .text._ZN9psxsplash12SceneManager16rebuildAgentPath* .text._ZN9psxsplash12SceneManager20setActorAgentEnabled*
          .text._Z*9psxsplash11CDRomHelper* .text._Z*9psxsplash9KeyOnTurn* .text._Z*9psxsplash17FileLoaderArchive*
          .text._Z*9psxsplash13CompactReader* .text._ZN9psxsplash8Renderer11GetInstance* .text._Z*9psxsplash3Lua15FunctionWrapper*)
    }
    .unused_cutscene : ALIGN(8) {
        __unused_cutscene_start = .;
        */cutscene.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        */interpolation.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        */animation.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        . = ALIGN(8);
        __unused_cutscene_end = .;
    }
    .unused_skin : ALIGN(8) {
        __unused_skin_start = .;
        */skinmesh.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        */skinpose.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        */skinned.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        */skinnedanim.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        . = ALIGN(8);
        __unused_skin_end = .;
    }
    .unused_sprites : ALIGN(8) {
        __unused_sprites_start = .;
        */spritesystem.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        */spritemath.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        */tilesystem.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        */tilemath.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        */sprite.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        */tile.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        . = ALIGN(8);
        __unused_sprites_end = .;
    }
    .unused_particles : ALIGN(8) {
        __unused_particles_start = .;
        */particlesystem.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        */particles.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        . = ALIGN(8);
        __unused_particles_end = .;
    }
    .unused_terrain : ALIGN(8) {
        __unused_terrain_start = .;
        */terrain.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        */terrainrender.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        . = ALIGN(8);
        __unused_terrain_end = .;
    }
    .unused_shadows : ALIGN(8) {
        __unused_shadows_start = .;
        */shadowrender.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        . = ALIGN(8);
        __unused_shadows_end = .;
    }
    .unused_net : ALIGN(8) {
        __unused_net_start = .;
        *sio1.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1* .rodata.str* .bss._ZN9psxsplash14NetworkManager* .bss._ZN9psxsplash4Sio1*)
        *pcdrvsocket.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1* .rodata.str* .bss._ZN9psxsplash14NetworkManager* .bss._ZN9psxsplash4Sio1*)
        *netlink.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1* .rodata.str* .bss._ZN9psxsplash14NetworkManager* .bss._ZN9psxsplash4Sio1*)
        *networkmanager.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1* .rodata.str* .bss._ZN9psxsplash14NetworkManager* .bss._ZN9psxsplash4Sio1*)
        */net.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1* .rodata.str* .bss._ZN9psxsplash14NetworkManager* .bss._ZN9psxsplash4Sio1*)
        . = ALIGN(8);
        __unused_net_end = .;
    }
    .unused_movie : ALIGN(8) {
        __unused_movie_start = .;
        *movieplayer.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        *movietexture.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        *srt.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        *scenemovie.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        */movie.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        *str-player.*o(.text .text.* .rodata .rodata.* .data .data.*)
        *bsdec.*o(.text .text.* .rodata .rodata.* .data .data.*)
        . = ALIGN(8);
        __unused_movie_end = .;
    }
    .unused_agents : ALIGN(8) {
        __unused_agents_start = .;
        *sceneagents.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        */agent.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        . = ALIGN(8);
        __unused_agents_end = .;
    }
    .unused_memcard : ALIGN(8) {
        __unused_memcard_start = .;
        *memorycardmanager.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        */memcard.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        . = ALIGN(8);
        __unused_memcard_end = .;
    }
    .unused_music : ALIGN(8) {
        __unused_music_start = .;
        *songplayer.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        */music.*o(.text._Z*9psxsplash* .text._ZN12_GLOBAL__N_1* .rodata._Z*9psxsplash* .rodata._ZN12_GLOBAL__N_1*)
        *xmplayer.*o(.text .text.* .rodata .rodata.* .data .data.*)
        . = ALIGN(8);
        __unused_music_end = .;
    }
    .bootlogo : ALIGN(8) {
        __boot_logo_start = .;
        *bootlogo.*o(.text._ZN9psxsplash8BootLogo* .text._ZNK9psxsplash8BootLogo* .text._ZZN9psxsplash8BootLogo*
                     .text._ZN12_GLOBAL__N_1* .rodata._ZN9psxsplash8bootlogo*)
        . = ALIGN(8);
        __boot_logo_end = .;
    }
}
INSERT AFTER .rodata;
__boot_logo_size = __boot_logo_end - __boot_logo_start;
/* For the engine's tag: the feature's bit number, and the size. */
__unused_cutscene_tag = 5 << 24 | (__unused_cutscene_end - __unused_cutscene_start);
__unused_skin_tag = 4 << 24 | (__unused_skin_end - __unused_skin_start);
__unused_sprites_tag = 3 << 24 | (__unused_sprites_end - __unused_sprites_start);
__unused_particles_tag = 15 << 24 | (__unused_particles_end - __unused_particles_start);
__unused_terrain_tag = 27 << 24 | (__unused_terrain_end - __unused_terrain_start);
__unused_shadows_tag = 12 << 24 | (__unused_shadows_end - __unused_shadows_start);
__unused_net_tag = 1 << 24 | (__unused_net_end - __unused_net_start);
__unused_movie_tag = 16 << 24 | (__unused_movie_end - __unused_movie_start);
__unused_agents_tag = 10 << 24 | (__unused_agents_end - __unused_agents_start);
__unused_memcard_tag = 8 << 24 | (__unused_memcard_end - __unused_memcard_start);
__unused_music_tag = 26 << 24 | (__unused_music_end - __unused_music_start);
