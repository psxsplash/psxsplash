#include "../facing.hh"
#include "../gtemath.hh"
#include "../lightgte.hh"
#include "internal.hh"

#include <psyqo/alloc.h>
#include <psyqo/gte-math.hh>

void psxsplash::Renderer::prepareObjectLights(const GameObject* obj, const psyqo::Matrix33& drawn) {
    const int32_t pos[3] = {obj->position.x.raw(), obj->position.y.raw(), obj->position.z.raw()};
    int32_t rot[3][3];
    for (int i = 0; i < 3; i++) {
        rot[i][0] = drawn.vs[i].x.raw();
        rot[i][1] = drawn.vs[i].y.raw();
        rot[i][2] = drawn.vs[i].z.raw();
    }
    const int32_t aabbMin[3] = {obj->aabbMinX, obj->aabbMinY, obj->aabbMinZ};
    const int32_t aabbMax[3] = {obj->aabbMaxX, obj->aabbMaxY, obj->aabbMaxZ};
    if (lightmath::prepare(m_lights, m_lightCount, pos, rot, aabbMin, aabbMax, m_objLights) == 0) return;
    for (int i = 0; i < m_objLights.count; i++)
        m_objLights.lights[i].colourLut = colourLutFor(m_objLights.lights[i].sceneIndex);
    loadLightState(m_objLights);
}

// Finds out whether a light reaches the object, and whether its lit colours
// can come out of the cache.
void psxsplash::Renderer::beginObjectLights(const GameObject* obj, const psyqo::Matrix33& drawn) {
    m_objLightsSmooth = obj->isDynamicLitSmooth();
    m_objCache = nullptr;
    const uint32_t i = uint32_t(obj - m_litFirstObject);
    lightcache::Entry* e = i < m_litObjectCount ? m_litByObject[i] : nullptr;
    // A mesh turned to the camera is lit anew whenever the camera moves.
    if (e && obj->facing() == facing::OFF) {
        const uint32_t frame = uint32_t(m_frameCount);
        if (e->frame != frame) {
            const int32_t pos[3] = {obj->position.x.raw(), obj->position.y.raw(), obj->position.z.raw()};
            static_assert(sizeof(obj->rotation) == 9 * sizeof(int32_t));
            lightcache::begin(*e, frame, m_lights, m_lightCount, pos, reinterpret_cast<const int32_t*>(&obj->rotation),
                              &obj->aabbMinX, &obj->aabbMaxX, obj->polygons);
        }
        m_objLit = e->reached;
        if (!m_objLit) return;
        if (e->ready) {
            m_objCache = e;
            m_litObject = obj;
            m_objLights.count = 0;  // prepared for the first triangle that is not in the cache
            return;
        }
    }
    prepareObjectLights(obj, drawn);
    m_objLit = m_objLights.count > 0;
}

// Adds the object's lights to the triangle's three corner colours. Pieces of a
// split or clipped triangle never come here, so tri is one of the object's own.
void psxsplash::Renderer::lightTriangle(const Tri& tri, psyqo::Color c[3]) {
    lightcache::Entry* const cache = m_objCache;
    uint32_t i = 0;
    if (cache) i = m_litObject->isCompact() ? CompactReader::indexOf(tri) : uint32_t(&tri - m_litObject->polygons);
    if (cache) {
        if (const lightcache::Lit* l = lightcache::find(*cache, i)) {
            for (int k = 0; k < 3; k++) c[k].packed = l->c[k];
            return;
        }
        if (m_objLights.count == 0) offScratchpad([&] { prepareObjectLights(m_litObject, m_litObject->rotation); });
    }
    // Only a triangle that is lit now needs its positions.
    if (tri.flags & COMPACT_NO_POSITIONS_FLAG) CompactReader::positions(const_cast<Tri&>(tri));
    if (m_objLightsSmooth) applyPointLightsSmooth(m_objLights, tri, c);
    else applyPointLightsFlat(m_objLights, tri, c);
    if (cache) lightcache::store(*cache, i, c[0].packed, c[1].packed, c[2].packed);
}

// The cache of the scene's runtime-lit meshes, in one block. Taken after
// everything else a scene loads, and only out of memory there is plenty of: a
// mesh that does not fit is lit every frame.
void psxsplash::Renderer::allocateLightCache(GameObject* const* objects, uint32_t count) {
    freeLightCache();
    if (m_lightCount == 0 || count == 0) return;
    auto lit = [&](uint32_t i) {
        const GameObject* o = objects[i];
        return o->isDynamicLit() && !o->isSkinned() && o->facing() == facing::OFF && o->polygons && o->polyCount > 0;
    };
    auto bytesOf = [&](uint32_t i) {
        return uint32_t(sizeof(lightcache::Entry)) + objects[i]->polyCount * uint32_t(sizeof(lightcache::Lit));
    };
    uint32_t need = count * sizeof(lightcache::Entry*);
    bool any = false;
    for (uint32_t i = 0; i < count; i++)
        if (lit(i) && need + bytesOf(i) <= LIGHT_CACHE_MAX) {
            need += bytesOf(i);
            any = true;
        }
    if (!any) return;
    void* spare = psyqo_malloc(need + LIGHT_CACHE_LEAVE_FREE);
    if (!spare) return;
    psyqo_free(spare);
    auto* block = static_cast<uint8_t*>(psyqo_malloc(need));
    if (!block) return;
    __builtin_memset(block, 0, need);
    m_litByObject = reinterpret_cast<lightcache::Entry**>(block);
    m_litFirstObject = objects[0];
    m_litObjectCount = count;
    uint32_t used = count * sizeof(lightcache::Entry*);
    for (uint32_t i = 0; i < count; i++) {
        if (!lit(i) || used + bytesOf(i) > LIGHT_CACHE_MAX) continue;
        auto* e = reinterpret_cast<lightcache::Entry*>(block + used);
        e->triangles = reinterpret_cast<lightcache::Lit*>(e + 1);
        e->triCount = objects[i]->polyCount;
        e->frame = uint32_t(m_frameCount) - 1;
        e->generation = 1;
        m_litByObject[i] = e;
        used += bytesOf(i);
    }
}

void psxsplash::Renderer::freeLightCache() {
    if (m_litByObject) psyqo_free(m_litByObject);
    m_litByObject = nullptr;
    m_litFirstObject = nullptr;
    m_litObjectCount = 0;
    m_objCache = nullptr;
}

const uint32_t* psxsplash::Renderer::colourLutFor(int sceneIndex) {
    const PointLight& l = m_lights[sceneIndex];
    ColourLut& lut = m_colourLuts[sceneIndex];
    const uint32_t key = (uint32_t)l.r | ((uint32_t)l.g << 8) | ((uint32_t)l.b << 16);
    if (lut.key != key || lut.intensity != l.intensity) {
        lut.key = key;
        lut.intensity = l.intensity;
        const int32_t cr = (l.r * l.intensity) >> 12, cg = (l.g * l.intensity) >> 12,
                      cb = (l.b * l.intensity) >> 12;
        for (int i = 0; i < lightmath::kColourLutSize; i++)
            lut.rgb[i] = lightmath::lutColour(cr, cg, cb, i << lightmath::kColourLutShift);
    }
    return lut.rgb;
}
