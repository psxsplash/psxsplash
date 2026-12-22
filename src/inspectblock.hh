#pragma once

#include <stdint.h>

#include <psyqo/vector.hh>

#include "gameobject.hh"

// Where the running scene's state is, for an editor that shows and changes it
// while the game runs in an emulator.
//
// The editor's script in pcsx-redux finds g_inspect the way it finds
// g_captureTag (capturetag.hh): one scan of main RAM for the 8 magic bytes
// "PSXSPINS" with `version` == 1 right after them. The engine fills the block
// once at the end of a scene load and empties it before a scene goes; nothing
// is done per frame.
//
// Layout of g_inspect (little-endian, 4-aligned, 48 bytes):
//   +0   char[8]  magic      "PSXSPINS"
//   +8   uint32   version    1
//   +12  uint32   loads      scene loads since boot, a reload counts
//   +16  int32    scene      index of the scene
//   +20  uint32   objects    number of objects, 0 while no scene is up
//   +24  pointer  table      that many GameObject pointers, in splashpack order
//   +28  uint32   names      number of names, 0 when the scene carries none
//   +32  pointer  nameTable  that many C strings, parallel to `table`
//   +36  pointer  player     the player's position, 3 x int32 4.12
//   +40  pointer  camera     the camera's position, likewise
//   +44  uint32   size       size of a GameObject
//
// A GameObject has its position at +4 (3 x int32 4.12), rotation at +16
// (9 x int32 4.12, by rows), flags at +56 and world bounds at +68 (min then
// max, 6 x int32 4.12). Whoever writes a position adds the same change to the
// bounds and sets bit 3 of the flags, or culling goes by the old place. A
// collider keeps the place it was registered at, as after a script's move.

namespace psxsplash {

struct InspectBlock {
    char magic[8];
    uint32_t version;
    uint32_t loads;
    int32_t scene;
    uint32_t objects;
    GameObject* const* table;
    uint32_t names;
    const char* const* nameTable;
    const psyqo::Vec3* player;
    const psyqo::Vec3* camera;
    uint32_t size;
};
static_assert(sizeof(void*) != 4 || sizeof(InspectBlock) == 48, "InspectBlock's layout is documented");
static_assert(sizeof(void*) != 4 ||
                  (__builtin_offsetof(GameObject, position) == 4 && __builtin_offsetof(GameObject, rotation) == 16 &&
                   __builtin_offsetof(GameObject, flagsAsInt) == 56 && __builtin_offsetof(GameObject, aabbMinX) == 68),
              "GameObject's layout is documented");

}  // namespace psxsplash
