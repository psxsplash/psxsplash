#pragma once

#include <stdint.h>

#include "audiomanager.hh"

namespace psxsplash {

/// Plays one XM song on the SPU with nugget's xmplayer.
///
/// A song is two files from xmconv: MUSIC/<NAME>.XMP, the patterns, which stay in RAM while it
/// plays, and MUSIC/<NAME>.SMP, the samples, which go to sound RAM. It has the voices from 0 up,
/// one per channel, and a fixed place in sound RAM (AudioManager::c_songCeiling); clips keep to the
/// rest, so it plays on through a scene load.
///
/// Root counter 2's interrupt drives it, so the frame rate does not set the tempo and a load does not
/// stop it. The time itself is root counter 1's, the hblanks psyqo leaves running.
class SongPlayer {
  public:
    static constexpr unsigned c_nameSize = 16;

    static SongPlayer& Get();

    /// Root counter 2: a free running system clock / 8, with an interrupt at its target.
    static constexpr uint16_t c_timerMode = 0x250;

    /// Once, after GPU::initialize().
    void prepare();

    /// Plays MUSIC/<name>, already in upper case, from the start. Reads the disc, so the drive has to
    /// be awake and idle. Whatever played before stops.
    bool start(const char* name, AudioManager& audio);
    void stop(AudioManager& audio);

    /// Moves the song to the bottom of an empty heap, between two scenes, so it does not split the
    /// memory the next one needs.
    void compact();

    /// Once per frame: catches up if the interrupt was lost.
    void tick();

    bool playing() const { return m_song != nullptr; }
    bool playing(const char* name) const;
    void setVolume(int volume);  // 0 to 128
    unsigned order() const;
    unsigned row() const;

    // What a script asked for, done at the start of the next frame (SceneManager::serviceSong).
    void request(const char* name);
    void requestStop();
    enum class Request : uint8_t { None, Play, Stop };
    Request pending() const { return m_request; }
    const char* requested() const { return m_requested; }
    void clearRequest() { m_request = Request::None; }

  private:
    void service();
    void arm();
    void aim(int wait);
    void disarm();

    uint8_t* m_song = nullptr;
    uint32_t m_songSize = 0;
    uint16_t m_next = 0;  // root counter 1 at the next XM_Poll
    Request m_request = Request::None;
    char m_name[c_nameSize] = {};
    char m_requested[c_nameSize] = {};
};

}  // namespace psxsplash
