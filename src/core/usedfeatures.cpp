#include "usedfeatures.hh"

#include <psyqo/alloc.h>
#include <psyqo/kernel.hh>
#include <psyqo/xprintf.h>

// reclaim.ld. A feature the build leaves out has an empty piece.
extern "C" {
extern char __unused_net_start, __unused_net_end, __unused_movie_start, __unused_movie_end;
extern char __unused_agents_start, __unused_agents_end, __unused_memcard_start, __unused_memcard_end;
extern char __unused_music_start, __unused_music_end, __unused_cutscene_start, __unused_cutscene_end;
extern char __unused_skin_start, __unused_skin_end, __unused_sprites_start, __unused_sprites_end;
extern char __unused_particles_start, __unused_particles_end, __unused_terrain_start, __unused_terrain_end;
extern char __unused_shadows_start, __unused_shadows_end;
}

namespace psxsplash::features {

uint32_t g_gone = 0;

namespace {

struct Piece {
    Feature feature;
    const char* name;
    char* start;
    char* end;
};

// From the last in the image to the first, as psyqo_heap_add wants them.
const Piece c_pieces[] = {
    {Feature::Music, "music", &__unused_music_start, &__unused_music_end},
    {Feature::MemCard, "memory card", &__unused_memcard_start, &__unused_memcard_end},
    {Feature::Agents, "agents", &__unused_agents_start, &__unused_agents_end},
    {Feature::Movie, "movies", &__unused_movie_start, &__unused_movie_end},
    {Feature::Net, "networking", &__unused_net_start, &__unused_net_end},
    {Feature::Shadows, "shadows", &__unused_shadows_start, &__unused_shadows_end},
    {Feature::Terrain, "terrain", &__unused_terrain_start, &__unused_terrain_end},
    {Feature::Particles, "particles", &__unused_particles_start, &__unused_particles_end},
    {Feature::Sprites, "sprites", &__unused_sprites_start, &__unused_sprites_end},
    {Feature::Skin, "skinned meshes", &__unused_skin_start, &__unused_skin_end},
    {Feature::Cutscene, "cutscenes", &__unused_cutscene_start, &__unused_cutscene_end},
};

bool s_decided = false;

}  // namespace

void setUnused(uint32_t unused) {
    if (s_decided) {
        for (const Piece& p : c_pieces) {
            const uint32_t bit = 1u << static_cast<unsigned>(p.feature);
            if (!(g_gone & bit) || (unused & bit)) continue;
            printf("Splashpack: this scene uses %s, and the game's first scene said no scene does. Export them all again\n",
                   p.name);
            psyqo::Kernel::abort("a scene needs a feature the first one gave away");
        }
        return;
    }
    s_decided = true;
    // An emitter's particles are cells of a sprite sheet.
    if (!(unused & (1u << static_cast<unsigned>(Feature::Particles)))) unused &= ~(1u << static_cast<unsigned>(Feature::Sprites));
    for (const Piece& p : c_pieces) {
        const uint32_t bit = 1u << static_cast<unsigned>(p.feature);
        if (!(unused & bit) || p.start == p.end) continue;
        // break instructions: a call into it stops right there, for as long as nothing else is in the memory.
        for (uint32_t* w = reinterpret_cast<uint32_t*>(p.start); w != reinterpret_cast<uint32_t*>(p.end); w++) *w = 0x0000000d;
        if (!psyqo_heap_add(p.start, p.end - p.start)) continue;
        g_gone |= bit;
    }
}

}  // namespace psxsplash::features
