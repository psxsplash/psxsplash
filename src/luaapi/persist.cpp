#include "luaapi.hh"
#include "../core/streq.hh"
#include "helpers.hh"

#include <psyqo/xprintf.h>

namespace psxsplash {

void LuaAPI::RegisterPersist(psyqo::Lua& L) {
    // ========================================================================
    // PERSIST API
    // ========================================================================
    L.newTable();  // Persist table
    
    static const Function kFunctions[] = {
        {"Get", Persist_Get},
        {"Set", Persist_Set},
    };
    Add(L, kFunctions);
    L.setGlobal("Persist");
}

// ============================================================================
// PERSIST API IMPLEMENTATION
// ============================================================================

struct PersistEntry {
    char key[32];
    lua_Number value;
    bool used;
};

static PersistEntry s_persistData[16] = {};


static void strcopy(char* dst, const char* src, int maxLen) {
    int i = 0;
    for (; i < maxLen - 1 && src[i]; i++) dst[i] = src[i];
    dst[i] = '\0';
}

static const PersistEntry* findPersist(const char* key) {
    for (const auto& e : s_persistData)
        if (e.used && streq(e.key, key)) return &e;
    return nullptr;
}

int LuaAPI::Persist_Get(lua_State* L) {
    psyqo::Lua lua(L);
    const char* key = lua.toString(1);
    const PersistEntry* entry = key ? findPersist(key) : nullptr;
    if (entry) lua.pushNumber(entry->value);
    else lua.push();  // nil
    return 1;
}

int LuaAPI::PersistNumber(const char* key, int fallback) {
    const PersistEntry* entry = findPersist(key);
    return entry ? (int)entry->value : fallback;
}

int LuaAPI::Persist_Set(lua_State* L) {
    psyqo::Lua lua(L);
    const char* key = lua.toString(1);
    if (!key) return 0;
    if (__builtin_strlen(key) >= sizeof(s_persistData[0].key)) {
        printf("Persist.Set: the key '%s' is longer than %d characters, not kept\n", key, (int)sizeof(s_persistData[0].key) - 1);
        return 0;
    }
    PersistEntry* entry = nullptr;
    for (auto& e : s_persistData) {
        if (e.used && streq(e.key, key)) {
            entry = &e;
            break;
        }
        if (!e.used && !entry) entry = &e;
    }
    // nil takes the key out, as it does in a table, and so does false: what is
    // read back is a number, and 0 counts as true in Lua.
    if (lua.isNoneOrNil(2) || (lua.isBoolean(2) && !lua.toBoolean(2))) {
        if (entry) entry->used = false;
        return 0;
    }
    if (!lua.isNumber(2) && !lua.isBoolean(2)) {
        printf("Persist.Set: '%s' keeps a whole number or a boolean, not a FixedPoint or a table\n", key);
        return 0;
    }
    if (!entry) {
        printf("Persist.Set: no room for '%s', %d keys are kept\n", key, (int)(sizeof(s_persistData) / sizeof(s_persistData[0])));
        return 0;
    }
    if (!entry->used) strcopy(entry->key, key, sizeof(entry->key));
    entry->value = lua.isBoolean(2) ? 1 : lua.toNumber(2);
    entry->used = true;
    return 0;
}

void LuaAPI::PersistClear() {
    for (int i = 0; i < 16; i++) {
        s_persistData[i].used = false;
    }
}

}  // namespace psxsplash
