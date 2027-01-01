#include "songplayer.hh"

#include <psyqo/alloc.h>
#include <psyqo/hardware/cpu.hh>
#include <psyqo/kernel.hh>
#include <psyqo/xprintf.h>

#include "common/hardware/counters.h"
#include "common/kernel/events.h"
#include "common/syscalls/syscalls.h"
#include "../storage/fileloader_archive.hh"
#include "../core/irqack.hh"
#include "keyon.hh"
#include "../core/streq.hh"

extern "C" {
#include "players/xmplayer/xmplayer.h"
}

namespace psxsplash {

namespace {
constexpr auto c_irq = psyqo::Hardware::CPU::IRQ::Timer2;

uint16_t hblanks() { return KeyOnTurn::hblanks(); }

// xmconv's files start with a header; sampleBytes is what the upload reads.
const XMSongHeader* header(const uint8_t* song) { return reinterpret_cast<const XMSongHeader*>(song); }

uint8_t* load(const char* name, const char* extension, int& size) {
    char path[32];
    snprintf(path, sizeof path, "MUSIC/%s.%s", name, extension);
    auto& loader = FileLoaderArchive::Get();
    const uint32_t bytes = loader.loadSize(path);
    if (!bytes) {
        printf("Music: no %s\n", path);
        return nullptr;
    }
    // The loader allocates with `new`, and nothing can see that fail.
    void* room = psyqo_malloc(bytes);
    if (!room) {
        printf("Music: %s does not fit in the heap\n", path);
        return nullptr;
    }
    psyqo_free(room);
    uint8_t* data = loader.LoadFileSync(path, size);
    if (!data) printf("Music: cannot read %s\n", path);
    return data;
}
}  // namespace

SongPlayer& SongPlayer::Get() {
    static SongPlayer s_player;
    return s_player;
}

void SongPlayer::prepare() {
    COUNTERS[2].mode = c_timerMode;
    if (psyqo::Kernel::isKernelTakenOver()) {
        psyqo::Kernel::queueIRQHandler(psyqo::Kernel::IRQ::Timer2, []() { Get().service(); });
    } else {
        const uint32_t event =
            psyqo::Kernel::openEvent(0xf2000002, 2, EVENT_MODE_CALLBACK, []() { Get().service(); });
        syscall_enableEvent(event);
        syscall_setTimerAutoAck(2, 1);
    }
}

void SongPlayer::arm() {
    m_next = hblanks() + 2;
    aim(2);
    ackIrq(c_irq);
    psyqo::Hardware::CPU::IMask.set(c_irq);
}

// The next interrupt, in that many hblanks or as far as the counter reaches before.
void SongPlayer::aim(int wait) {
    if (wait < 2) wait = 2;
    // A hblank is 269 to 271 of the counter's ticks, and a turn of it 65536.
    if (wait > 200) wait = 200;
    uint16_t target = COUNTERS[2].value + wait * 270 + 100;
    // PCSX-Redux raises no interrupt for a target of 0 or FFFFh, and one that never comes leaves the
    // song standing until the next tick(), which a scene load puts off by a second or more.
    if (target == 0 || target == 0xffff) target = 1;
    COUNTERS[2].target = target;
}

void SongPlayer::disarm() {
    psyqo::Hardware::CPU::IMask.clear(c_irq);
    psyqo::Hardware::CPU::flushWriteQueue();
}

// At interrupt time, or from tick() with interrupts off.
void SongPlayer::service() {
    if (!m_song) return;
    // Late by more than a few ticks (interrupts were off for that long): drop the arrears rather
    // than play them at once.
    if (static_cast<int16_t>(hblanks() - m_next) > 2000) m_next = hblanks();
    const int wait = static_cast<int16_t>(m_next - hblanks());
    // One tick at a time, and none on top of a key-on the SPU has not seen: the next comes two hblanks on.
    if (wait <= 0 && !KeyOnTurn::taken()) {
        XM_Poll();
        KeyOnTurn::note();
        m_next += XM_hblanks;
    }
    aim(static_cast<int16_t>(m_next - hblanks()));
}

void SongPlayer::tick() {
    if (!m_song) return;
    psyqo::Kernel::fastEnterCriticalSection();
    service();
    psyqo::Kernel::fastLeaveCriticalSection();
}

bool SongPlayer::start(const char* name, AudioManager& audio) {
    stop(audio);

    int songSize = 0, sampleSize = 0;
    uint8_t* song = load(name, "XMP", songSize);
    uint8_t* samples = song ? load(name, "SMP", sampleSize) : nullptr;
    const unsigned channels = song && songSize >= int(sizeof(XMSongHeader)) ? XM_Check(song) : 0;
    bool ok = samples && channels && header(song)->sampleBytes <= uint32_t(sampleSize);
    if (samples && !ok) printf("Music: %s is not a song this player reads\n", name);
    uint32_t address = 0;
    if (ok) {
        address = audio.reserveSong(channels, (header(song)->sampleBytes + 63) & ~63u);
        ok = address != 0;
        if (!ok) printf("Music: %s does not fit in sound RAM above the clips and banks\n", name);
    }
    if (ok) {
        XM_LoadShared(song, samples, address);
        m_song = song;
        m_songSize = songSize;
        __builtin_memcpy(m_name, name, c_nameSize);
        arm();
    } else if (song) {
        FileLoader::Get().FreeFile(song);
    }
    if (samples) FileLoader::Get().FreeFile(samples);
    return ok;
}

void SongPlayer::stop(AudioManager& audio) {
    if (!m_song) return;
    disarm();
    FileLoader::Get().FreeFile(m_song);
    m_song = nullptr;
    audio.releaseSong();
}

void SongPlayer::compact() {
    if (!m_song) return;
    uint8_t* copy = static_cast<uint8_t*>(psyqo_malloc(m_songSize));
    if (!copy) return;
    if (copy > m_song) {
        psyqo_free(copy);
        return;
    }
    __builtin_memcpy(copy, m_song, m_songSize);
    uint8_t* old = m_song;
    psyqo::Kernel::fastEnterCriticalSection();
    XM_Relocate(copy);
    m_song = copy;
    psyqo::Kernel::fastLeaveCriticalSection();
    psyqo_free(old);
}

bool SongPlayer::playing(const char* name) const { return m_song && streq(m_name, name); }

void SongPlayer::setVolume(int volume) {
    if (volume < 0) volume = 0;
    if (volume > 128) volume = 128;
    XM_SetMusicVolume(volume * 128);  // 16384 is the player's own full scale
}

unsigned SongPlayer::order() const { return m_song ? XM_CurrentOrder : 0; }
unsigned SongPlayer::row() const { return m_song ? XM_CurrentRow : 0; }

void SongPlayer::request(const char* name) {
    // Asking for the song that plays leaves it alone, and takes back a stop not yet done.
    if (playing(name)) {
        m_request = Request::None;
        return;
    }
    __builtin_memcpy(m_requested, name, c_nameSize);
    m_request = Request::Play;
}

void SongPlayer::requestStop() { m_request = Request::Stop; }

}  // namespace psxsplash
