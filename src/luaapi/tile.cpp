#include "../luaapi.hh"
#include "../scenemanager.hh"
#include "../tilesystem.hh"
#include "helpers.hh"

namespace psxsplash {

void LuaAPI::RegisterTile(psyqo::Lua& L) {
    // ========================================================================
    // TILE API
    // ========================================================================
    L.newTable();  // Tile table

    L.push(Tile_Walkable);
    L.setField(-2, "Walkable");
    L.push(Tile_RayClear);
    L.setField(-2, "RayClear");
    L.push(Tile_MoveActor);
    L.setField(-2, "MoveActor");
    L.push(Tile_Active);
    L.setField(-2, "Active");
    L.push(Tile_MapSize);
    L.setField(-2, "MapSize");
    L.push(Tile_ObjectCount);
    L.setField(-2, "ObjectCount");
    L.push(Tile_ObjectAt);
    L.setField(-2, "ObjectAt");

    // No Tile.KIND here on purpose: the engine attaches no meaning to an object's
    // kind byte. A game defines its own kind constants, and the values only have
    // to agree with what its tilemap was painted with.
    L.setGlobal("Tile");
}

// ============================================================================
// TILE
// ============================================================================

int LuaAPI::Tile_Walkable(lua_State* L) {
    psyqo::Lua lua(L);
    // No map means no walls: a scene without a tilemap keeps free movement, so
    // the collision check callers make is a no-op there rather than a wall
    // everywhere. Off the edge of a map that DOES exist is not walkable.
    if (!s_tileSystem || !s_tileSystem->active()) {
        lua.push(true);
        return 1;
    }
    const int32_t px = static_cast<int32_t>(lua.checkNumber(1));
    const int32_t pz = static_cast<int32_t>(lua.checkNumber(2));
    lua.push(s_tileSystem->walkableAtPixel(px, pz));
    return 1;
}

// Tile.RayClear(x0, z0, x1, z1) -> bool
//
// Is there an unobstructed straight line between two world pixels? This is the
// primitive a game needs for line-of-sight, and it is native for the same reason
// collision is: doing it in Lua costs one Tile.Walkable call per sample, which is
// hundreds of Lua-to-C++ transitions per frame on a 33MHz CPU.
//
// A scene with no tilemap reports true - nothing exists to block a view - which
// matches how Tile.Walkable and Tile.MoveActor degrade without a map.
int LuaAPI::Tile_RayClear(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_tileSystem || !s_tileSystem->active()) {
        lua.push(true);
        return 1;
    }
    const int32_t x0 = static_cast<int32_t>(lua.checkNumber(1));
    const int32_t z0 = static_cast<int32_t>(lua.checkNumber(2));
    const int32_t x1 = static_cast<int32_t>(lua.checkNumber(3));
    const int32_t z1 = static_cast<int32_t>(lua.checkNumber(4));
    lua.push(s_tileSystem->sightClear(x0, z0, x1, z1));
    return 1;
}

// Tile.MoveActor(actor, dx, dz) -> newX, newZ
//
// Move an actor by (dx, dz) pixels on the tile ground plane, clamped against the
// map's walls in NATIVE code - the collision resolution belongs here, not in a
// per-frame Lua walkability dance. Each axis is tested on its own so a wall stops
// that direction while the actor keeps sliding along it, and X is resolved before
// Z so corners read cleanly. With no tilemap the full move is applied, so a caller
// can always route movement through this and get free movement where there is no
// map and wall collision where there is. Returns the resulting pixel position.
int LuaAPI::Tile_MoveActor(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_sceneManager || !lua.isTable(1)) {
        lua.push();
        return 1;
    }

    const uint16_t actorId = ReadActorId(lua, 1);
    psyqo::Vec3 pos;
    if (!s_sceneManager->getActorPosition(actorId, pos)) {
        lua.push();
        return 1;
    }

    const int32_t dx = static_cast<int32_t>(lua.checkNumber(2));
    const int32_t dz = static_cast<int32_t>(lua.checkNumber(3));

    // Tile.MoveActor(actor, dx, dz [, ignoreWalls])
    //
    // The optional fourth argument moves the actor without consulting the
    // tilemap at all. It exists because "solid to the world" is a property of
    // the MOVER, not of the map: a ghost, a spectator camera or anything else
    // that is present but not physical still wants the rest of this function -
    // the actor lookup, the integer-pixel semantics, the untouched y - and
    // reimplementing that in Lua to get around the collision check would mean
    // two movement paths that have to be kept in step.
    const bool ignoreWalls = lua.isBoolean(4) && lua.toBoolean(4);

    const int32_t px = pos.x.integer();
    const int32_t pz = pos.z.integer();
    int32_t nx = px, nz = pz;

    if (!ignoreWalls && s_tileSystem && s_tileSystem->active()) {
        if (dx != 0 && s_tileSystem->walkableAtPixel(px + dx, pz)) nx = px + dx;
        if (dz != 0 && s_tileSystem->walkableAtPixel(nx, pz + dz)) nz = pz + dz;
    } else {
        nx = px + dx;
        nz = pz + dz;
    }

    if (nx != px || nz != pz) {
        // Keep y untouched (a jumping/elevated actor must not be snapped down).
        pos.x = psyqo::FixedPoint<12>(nx * 4096, psyqo::FixedPoint<12>::RAW);
        pos.z = psyqo::FixedPoint<12>(nz * 4096, psyqo::FixedPoint<12>::RAW);
        s_sceneManager->setActorPosition(actorId, pos);
    }

    lua.pushNumber(nx);
    lua.pushNumber(nz);
    return 2;
}

int LuaAPI::Tile_Active(lua_State* L) {
    psyqo::Lua lua(L);
    lua.push(s_tileSystem && s_tileSystem->active());
    return 1;
}

int LuaAPI::Tile_MapSize(lua_State* L) {
    psyqo::Lua lua(L);
    if (!s_tileSystem || !s_tileSystem->active()) {
        lua.pushNumber(0);
        lua.pushNumber(0);
        lua.pushNumber(0);
        lua.pushNumber(0);
        return 4;
    }
    lua.pushNumber(s_tileSystem->width());
    lua.pushNumber(s_tileSystem->height());
    lua.pushNumber(s_tileSystem->tileW());
    lua.pushNumber(s_tileSystem->tileH());
    return 4;
}

int LuaAPI::Tile_ObjectCount(lua_State* L) {
    psyqo::Lua lua(L);
    lua.pushNumber(s_tileSystem ? s_tileSystem->objectCount() : 0);
    return 1;
}

// Tile.ObjectAt(i) -> kind, id, x, z  (1-based i; nil if out of range). The x/z
// are the object tile's CENTRE in world pixels, the natural point to stand on or
// to measure distance to.
int LuaAPI::Tile_ObjectAt(lua_State* L) {
    psyqo::Lua lua(L);
    const int idx = static_cast<int>(lua.checkNumber(1)) - 1;  // Lua is 1-based
    const TileObject* o = s_tileSystem ? s_tileSystem->object(idx) : nullptr;
    if (!o) {
        lua.push();
        return 1;
    }
    int32_t px = 0, pz = 0;
    s_tileSystem->objectCenterPixel(idx, &px, &pz);
    lua.pushNumber(o->kind);
    lua.pushNumber(o->id);
    lua.pushNumber(px);
    lua.pushNumber(pz);
    return 4;
}

}  // namespace psxsplash
