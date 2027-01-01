#include "../luaapi.hh"
#include "../luautility.hh"
#include "../scenemanager.hh"
#include "../skinmesh.hh"
#include "../streq.hh"
#include "helpers.hh"

#include <psyqo/atan2.hh>
#include <psyqo/gte-math.hh>
#include <psyqo/soft-math.hh>

namespace psxsplash {

void LuaAPI::RegisterSkinnedAnim(psyqo::Lua& L) {
    // ========================================================================
    // SKINNED ANIMATION API
    // ========================================================================
    L.newTable();

    L.push(SkinnedAnim_Play);
    L.setField(-2, "Play");

    L.push(SkinnedAnim_Stop);
    L.setField(-2, "Stop");

    L.push(SkinnedAnim_IsPlaying);
    L.setField(-2, "IsPlaying");

    L.push(SkinnedAnim_Pause);
    L.setField(-2, "Pause");

    L.push(SkinnedAnim_Resume);
    L.setField(-2, "Resume");

    L.push(SkinnedAnim_IsPaused);
    L.setField(-2, "IsPaused");

    L.push(SkinnedAnim_GetClip);
    L.setField(-2, "GetClip");

    L.push(SkinnedAnim_GetBone);
    L.setField(-2, "GetBone");

    L.setGlobal("SkinnedAnim");
}

// ============================================================================
// SKINNED ANIMATION API IMPLEMENTATION
// ============================================================================

// The skinned object an argument stands for: its handle, or its name (the
// first object with it, so a spawn pool's copies need the handle). -1 for none.
int LuaAPI::ReadSkin(psyqo::Lua& lua, int idx) {
    if (!s_sceneManager) return -1;
    if (lua.isTable(idx)) {
        const uint16_t actor = ReadActorId(lua, idx);
        return actor != 0xFFFF && actor > 0 ? s_sceneManager->skinAnimOfObject(actor - 1) : -1;
    }
    return lua.isString(idx) ? s_sceneManager->findSkinAnimByObjectName(lua.toString(idx)) : -1;
}

// One object's clip, or every one in the scene without an argument.
void LuaAPI::PauseSkins(psyqo::Lua lua, bool paused) {
    if (!s_sceneManager) return;
    auto set = [paused](int si) {
        SkinAnimState& state = s_sceneManager->getSkinAnimState(si);
        // Nothing to hold when its clip has ended, and any crossfade with it.
        state.paused = paused && (state.playing || state.fadeLength > 0);
    };
    if (lua.isNoneOrNil(1)) {
        for (int si = 0; si < s_sceneManager->getSkinnedMeshCount(); si++) set(si);
    } else if (const int si = ReadSkin(lua, 1); si >= 0) {
        set(si);
    }
}

int LuaAPI::SkinnedAnim_Pause(lua_State* L) {
    PauseSkins(L, true);
    return 0;
}

int LuaAPI::SkinnedAnim_Resume(lua_State* L) {
    PauseSkins(L, false);
    return 0;
}

int LuaAPI::SkinnedAnim_IsPaused(lua_State* L) {
    psyqo::Lua lua(L);
    const int si = ReadSkin(lua, 1);
    lua.push(si >= 0 && s_sceneManager->getSkinAnimState(si).paused);
    return 1;
}

int LuaAPI::SkinnedAnim_Play(lua_State* L) {
    psyqo::Lua lua(L);
    if (!lua.isString(2)) return 0;

    const char* clipName = lua.toString(2);

    int si = ReadSkin(lua, 1);
    if (si < 0) return 0;

    SkinAnimSet& animSet = s_sceneManager->getSkinAnimSet(si);
    SkinAnimState& animState = s_sceneManager->getSkinAnimState(si);

    // Find clip by name
    int clipIdx = -1;
    for (int ci = 0; ci < animSet.clipCount; ci++) {
        if (animSet.clips[ci].name && streq(animSet.clips[ci].name, clipName)) {
            clipIdx = ci;
            break;
        }
    }
    if (clipIdx < 0) return 0;

    bool loop = false;
    uint16_t fade = 0;
    int onCompleteRef = LUA_NOREF;

    if (lua.isTable(3)) {
        lua.getField(3, "loop");
        if (lua.isBoolean(-1)) loop = lua.toBoolean(-1);
        lua.pop();

        // fade: crossfade length in 30 fps frames from the pose being drawn.
        lua.getField(3, "fade");
        if (lua.isNumber(-1)) {
            int32_t f = static_cast<int32_t>(lua.toNumber(-1));
            fade = f <= 0 ? 0 : (f > 0xFFFF ? 0xFFFF : (uint16_t)f);
        }
        lua.pop();

        lua.getField(3, "onComplete");
        if (lua.isFunction(-1)) {
            onCompleteRef = lua.ref();  // pops and stores in registry
        } else {
            lua.pop();
        }
    }

    // Snapshot the outgoing clip before it is replaced (fade 0: snap).
    SkinPose_BeginFade(animSet, &animState, fade);
    animState.currentClip = (uint8_t)clipIdx;
    animState.currentFrame = 0;
    animState.subFrame = 0;
    animState.playing = true;
    animState.paused = false;
    animState.loop = loop;

    // Release old callback if any
    if (animState.luaCallbackRef != LUA_NOREF) {
        luaL_unref(L, LUA_REGISTRYINDEX, animState.luaCallbackRef);
    }
    animState.luaCallbackRef = onCompleteRef;

    return 0;
}

int LuaAPI::SkinnedAnim_Stop(lua_State* L) {
    psyqo::Lua lua(L);
    int si = ReadSkin(lua, 1);
    if (si < 0) return 0;

    SkinAnimState& animState = s_sceneManager->getSkinAnimState(si);
    animState.playing = false;
    animState.paused = false;
    SkinPose_BeginFade(s_sceneManager->getSkinAnimSet(si), &animState, 0);  // freeze on the current clip

    // Release callback
    if (animState.luaCallbackRef != LUA_NOREF) {
        luaL_unref(L, LUA_REGISTRYINDEX, animState.luaCallbackRef);
        animState.luaCallbackRef = LUA_NOREF;
    }

    return 0;
}

int LuaAPI::SkinnedAnim_IsPlaying(lua_State* L) {
    psyqo::Lua lua(L);
    int si = ReadSkin(lua, 1);
    if (si < 0) {
        lua.push(false);
        return 1;
    }

    lua.push(s_sceneManager->getSkinAnimState(si).playing);
    return 1;
}

// A joint's posed world transform. The skin matrix M (rotation boneRot,
// translation t) carries the joint's bind position, plus an offset given in the
// bone's own frame, into object space; the object's transform then takes it to
// the world. rot = objRot * boneRot, the frame the offset is measured in.
static bool SkinBoneWorld(const SkinAnimSet& set, const SkinAnimState& state, const GameObject& go,
                          int bi, const psyqo::Vec3& offset, psyqo::Vec3* pos, psyqo::Matrix33* rot) {
    // The same pose the renderer draws, frame lerp and crossfade included.
    BakedBoneMatrix pose;
    if (!set.bindPositions || bi < 0 || bi >= set.boneCount ||
        !SkinPose_ComputeBone(set, state, bi, &pose)) {
        return false;
    }
    psyqo::Matrix33 boneRot;
    for (int r = 0; r < 3; r++) {
        boneRot.vs[r].x.value = pose.r[r * 3];
        boneRot.vs[r].y.value = pose.r[r * 3 + 1];
        boneRot.vs[r].z.value = pose.r[r * 3 + 2];
    }

    const int16_t* bind = &set.bindPositions[bi * 3];
    psyqo::Vec3 p;
    p.x.value = bind[0] + offset.x.value;
    p.y.value = bind[1] + offset.y.value;
    p.z.value = bind[2] + offset.z.value;
    psyqo::Vec3 local;
    psyqo::SoftMath::matrixVecMul3(boneRot, p, &local);
    local.x.value += pose.t[0];
    local.y.value += pose.t[1];
    local.z.value += pose.t[2];

    psyqo::SoftMath::matrixVecMul3(go.rotation, local, pos);
    pos->x += go.position.x;
    pos->y += go.position.y;
    pos->z += go.position.z;
    *rot = psyqo::SoftMath::multiplyMatrix33(boneRot, go.rotation);
    return true;
}

// Splits R as Ry * Rx * Rz into three angles in pi units, the order and
// units Entity.SetRotation takes.
static psyqo::Vec3 RotationToPiUnits(const psyqo::Matrix33& rot) {
    int32_t r10 = rot.vs[1].x.value, r11 = rot.vs[1].y.value, r12 = rot.vs[1].z.value;
    int32_t c = psyqo::SoftMath::squareRoot(static_cast<uint32_t>(r10 * r10) + static_cast<uint32_t>(r11 * r11));
    psyqo::Angle rx = psyqo::atan2(-r12, c);
    psyqo::Angle ry, rz;
    if (c > 16) {
        ry = psyqo::atan2(rot.vs[0].z.value, rot.vs[2].z.value);
        rz = psyqo::atan2(r10, r11);
    } else {
        // Pointing straight up or down: roll and yaw are one axis.
        ry = psyqo::atan2(-rot.vs[2].x.value, rot.vs[0].x.value);
        rz.value = 0;
    }
    psyqo::Vec3 out;
    out.x = LuaUtility::ToFp12(rx);
    out.y = LuaUtility::ToFp12(ry);
    out.z = LuaUtility::ToFp12(rz);
    return out;
}

int LuaAPI::SkinnedAnim_GetBone(lua_State* L) {
    psyqo::Lua lua(L);
    int si = ReadSkin(lua, 1);
    if (si < 0) {
        lua.push();
        return 1;
    }
    const SkinAnimSet& set = s_sceneManager->getSkinAnimSet(si);
    const SkinAnimState& state = s_sceneManager->getSkinAnimState(si);
    GameObject* go = s_sceneManager->getGameObject(set.gameObjectIndex);

    int bi = -1;
    if (lua_type(L, 2) == LUA_TSTRING) {
        bi = SkinMesh_FindBone(set, lua.toString(2));
    } else if (lua.isNumber(2)) {
        bi = static_cast<int>(lua.toNumber(2));
    }

    // Optional offset in the bone's frame, in world units, and rotation in the
    // bone's frame, in Entity.SetRotation units. Read both before pushing
    // anything: a pushed result would sit where an absent argument was.
    psyqo::Vec3 offset;
    offset.x.value = offset.y.value = offset.z.value = 0;
    if (lua.isTable(3)) ReadVec3(lua, 3, offset.x, offset.y, offset.z);
    bool turn = lua.isTable(4);
    psyqo::Vec3 turnAngles;
    if (turn) ReadVec3(lua, 4, turnAngles.x, turnAngles.y, turnAngles.z);

    psyqo::Vec3 pos;
    psyqo::Matrix33 rot;
    if (!go || !SkinBoneWorld(set, state, *go, bi, offset, &pos, &rot)) {
        lua.push();
        return 1;
    }
    if (turn) {
        rot = psyqo::SoftMath::multiplyMatrix33(
            RotationFromPiUnits(turnAngles.x, turnAngles.y, turnAngles.z), rot);
    }
    PushVec3(lua, pos.x, pos.y, pos.z);
    psyqo::Vec3 angles = RotationToPiUnits(rot);
    PushVec3(lua, angles.x, angles.y, angles.z);
    return 2;
}

int LuaAPI::SkinnedAnim_GetClip(lua_State* L) {
    psyqo::Lua lua(L);
    int si = ReadSkin(lua, 1);
    if (si < 0) {
        lua_pushnil(L);
        return 1;
    }

    const SkinAnimSet& animSet = s_sceneManager->getSkinAnimSet(si);
    const SkinAnimState& animState = s_sceneManager->getSkinAnimState(si);

    if (animState.currentClip < animSet.clipCount &&
        animSet.clips[animState.currentClip].name) {
        lua.push(eastl::string_view(animSet.clips[animState.currentClip].name));
    } else {
        lua_pushnil(L);
    }
    return 1;
}

}  // namespace psxsplash
