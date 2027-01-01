#include "memorycardmanager.hh"

#include <psyqo/alloc.h>
#include <psyqo/gpu.hh>

#include "../lua/luatableserializer.hh"

namespace psxsplash {

// Scratch buffer for serialize/deserialize. 16 KiB comfortably covers a couple
// of card blocks of game state. It lives on the heap from the scene's first
// save or load until the scene is torn down (SceneManager::clearScene), so it
// is freed before the splashpack under it and leaves no hole.
static const char* const c_noBuffer = "not enough memory for the save buffer";

MemoryCardManager& MemoryCardManager::Get() {
    static MemoryCardManager instance;
    return instance;
}

uint8_t* MemoryCardManager::buffer() {
    if (!m_buffer) m_buffer = static_cast<uint8_t*>(psyqo_malloc(c_bufferSize));
    return m_buffer;
}

void MemoryCardManager::releaseBuffer() {
    if (m_buffer) psyqo_free(m_buffer);
    m_buffer = nullptr;
}

void MemoryCardManager::prepare(psyqo::GPU& gpu) {
    m_gpu = &gpu;
    m_card.prepare();
}

void MemoryCardManager::setConfig(const MemoryCardConfig& config) { m_config = config; }

bool MemoryCardManager::portFromIndex(int index, Port* outPort) {
    if (index == 0) {
        *outPort = Port::Port0;
        return true;
    }
    if (index == 1) {
        *outPort = Port::Port1;
        return true;
    }
    return false;
}

void MemoryCardManager::buildFilename(const char* key, char out[21]) {
    int p = 0;
    for (int i = 0; i < 2 && m_config.region[i]; i++) out[p++] = m_config.region[i];
    for (int i = 0; m_config.product[i] && p < 20; i++) out[p++] = m_config.product[i];
    if (key) {
        for (int i = 0; key[i] && p < 20; i++) out[p++] = key[i];
    }
    out[p] = '\0';
}

const char* MemoryCardManager::isPresent(Port port, bool* outPresent) {
    *outPresent = false;
    psyqo::MemoryCard::Error error = m_card.probeBlocking(port);
    if (error == psyqo::MemoryCard::Error::OK) {
        *outPresent = true;
        return nullptr;
    }
    if (error == psyqo::MemoryCard::Error::NoCard) {
        // Absence is a normal state, not an error.
        return nullptr;
    }
    return psyqo::MemoryCard::errorMessage(error);
}

const char* MemoryCardManager::format(Port port) {
    psyqo::MemoryCard::Error error = m_fs.formatBlocking(*m_gpu, port);
    if (error != psyqo::MemoryCard::Error::OK) return psyqo::MemoryCard::errorMessage(error);
    return nullptr;
}

const char* MemoryCardManager::save(Port port, const char* key, const char* titleOrNull, psyqo::Lua& lua,
                                    int tableIdx) {
    uint8_t* buf = buffer();
    if (!buf) return c_noBuffer;
    uint32_t size = 0;
    const char* serError = nullptr;
    if (!LuaTableSerializer::serialize(lua, tableIdx, buf, c_bufferSize, &size, &serError)) {
        return serError ? serError : "failed to serialize save data";
    }

    // psyqo encodes the BIOS save title to Shift-JIS itself, so hand it the
    // plain string rather than pre-encoding.
    const char* title = titleOrNull ? titleOrNull : m_config.titlePrefix;

    char filename[21];
    buildFilename(key, filename);

    psyqo::MemoryCard::Error error =
        m_fs.writeFileBlocking(*m_gpu, port, filename, title, m_config.icon, buf, size);
    if (error != psyqo::MemoryCard::Error::OK) return psyqo::MemoryCard::errorMessage(error);
    return nullptr;
}

const char* MemoryCardManager::load(Port port, const char* key, psyqo::Lua& lua) {
    uint8_t* buf = buffer();
    if (!buf) return c_noBuffer;
    char filename[21];
    buildFilename(key, filename);

    uint32_t length = 0;
    psyqo::MemoryCard::Error error =
        m_fs.readFileBlocking(*m_gpu, port, filename, buf, c_bufferSize, &length);
    if (error != psyqo::MemoryCard::Error::OK) return psyqo::MemoryCard::errorMessage(error);

    const char* deError = nullptr;
    if (!LuaTableSerializer::deserialize(lua, buf, length, &deError)) {
        return deError ? deError : "failed to deserialize save data";
    }
    return nullptr;
}

const char* MemoryCardManager::remove(Port port, const char* key) {
    char filename[21];
    buildFilename(key, filename);
    psyqo::MemoryCard::Error error = m_fs.deleteFileBlocking(*m_gpu, port, filename);
    if (error != psyqo::MemoryCard::Error::OK) return psyqo::MemoryCard::errorMessage(error);
    return nullptr;
}

const char* MemoryCardManager::freeBlocks(Port port, uint32_t* outBlocks) {
    psyqo::MemoryCard::Error error = m_fs.getFreeBlockCountBlocking(*m_gpu, port, outBlocks);
    if (error != psyqo::MemoryCard::Error::OK) return psyqo::MemoryCard::errorMessage(error);
    return nullptr;
}

const char* MemoryCardManager::listFiles(Port port, psyqo::MemoryCardFileSystem::FileEntry* out, uint32_t maxEntries,
                                         uint32_t* outCount) {
    psyqo::MemoryCard::Error error = m_fs.listFilesBlocking(*m_gpu, port, out, maxEntries, outCount);
    if (error != psyqo::MemoryCard::Error::OK) return psyqo::MemoryCard::errorMessage(error);
    return nullptr;
}

}  // namespace psxsplash
