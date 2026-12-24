#pragma once

#include <stdint.h>

namespace psxsplash {

static constexpr int MAX_AUDIO_CLIPS = 32;

static constexpr int MAX_VOICES = 24;

static constexpr uint32_t SPU_RAM_START = 0x1010;
static constexpr uint32_t SPU_RAM_END = 0x80000;

// The samples of a playing song end here, just below the largest reverb work area (reverb.hh), so
// they are out of the way of any scene's reverb and clips are left the bytes from the bottom up.
static constexpr uint32_t SONG_CEILING = SPU_RAM_END - 0x18040;

static constexpr uint32_t DEFAULT_ADSR = 0x000A000F;

struct AudioClip {
  uint32_t spuAddr;
  uint32_t size;
  uint16_t sampleRate;
  bool loop;
  bool loaded;
  bool reverbSend;  // voices playing this clip feed the reverb (EON)
};

/// Manages SPU voices and audio clip playback.
///
///   init()
///   loadClip(index, data, size, rate, loop) -> bool
///   play(clipIndex)                         -> channel
///   play(clipIndex, volume, pan)            -> channel
///   stopVoice(channel)
///   stopAll()
///   setVoiceVolume(channel, vol, pan)
///
/// Volume is 0-128 (0=silent, 128=max). Pan is 0-127 (64=center).
class AudioManager {
public:
  /// Initialize SPU hardware and reset state
  void init();

  /// The SPU hardware setup ALONE, with the clip table left alone.
  ///
  /// `init()` does two unrelated jobs - it programs the SPU and it empties the
  /// clip table - and the scene load needs them at two different moments. The
  /// ADPCM is uploaded before InitializeScene runs, so a full init() in there
  /// marks every clip unloaded a moment after it was loaded; but the SPU still
  /// has to be programmed on every scene, or the first thing that touches it
  /// (the title screen's PlayCDDA) does so on uninitialised hardware.
  void initHardware();

  /// Upload ADPCM data to SPU RAM and register as clip index.
  /// Data must be 16-byte aligned. Returns true on success.
  bool loadClip(int clipIndex, const uint8_t *adpcmData, uint32_t sizeBytes,
                uint16_t sampleRate, bool loop, bool reverbSend = false);

  // Keeps the top `bytes` of sound RAM for the reverb work area: a clip that
  // would reach into it is refused. Set before the clips are loaded.
  void reserveTop(uint32_t bytes) {
    m_ramEnd = SPU_RAM_END - bytes;
    if (m_songAddr && m_ramEnd > m_songAddr) m_ramEnd = m_songAddr;
  }

  // Gives a song voices 0 to voices - 1 and `bytes` of sound RAM under
  // SONG_CEILING, until releaseSong. Nothing here touches either in between,
  // scene loads included. Returns the address, or 0 when clips are in the way.
  uint32_t reserveSong(unsigned voices, uint32_t bytes);
  void releaseSong();

  // End of the loaded clips: the reverb work area must start at or above it.
  uint32_t getClipsEnd() const { return m_nextAddr; }

  /// Play a clip by index. Returns channel (0-23), or -1 if full.
  /// Volume: 0-128 (128=max). Pan: 0 (left) to 127 (right), 64 = center.
  int play(int clipIndex, int volume = 128, int pan = 64);

  /// Stop a specific channel
  void stopVoice(int channel);

  /// Stop all playing channels
  void stopAll();

  /// Set volume/pan on a playing channel
  void setVoiceVolume(int channel, int volume, int pan = 64);

  /// Get total SPU RAM used by loaded clips
  uint32_t getUsedSPURam() const { return m_nextAddr - SPU_RAM_START; }

  /// Get total SPU RAM available
  uint32_t getTotalSPURam() const { return SPU_RAM_END - SPU_RAM_START; }

  /// Get number of loaded clips
  int getLoadedClipCount() const;

  /// Reset all clips and free SPU RAM
  void reset();

private:
  uint32_t ownVoices() const { return 0x00FFFFFFu & ~((1u << m_songVoices) - 1); }

  void silence(uint32_t voices);

  /// Convert 0-128 volume to hardware 0-0x3FFF (fixed-volume mode)
  static uint16_t volToHw(int v);

  AudioClip m_clips[MAX_AUDIO_CLIPS];
  uint32_t m_nextAddr = SPU_RAM_START;
  uint32_t m_ramEnd = SPU_RAM_END;
  uint32_t m_songAddr = 0;    // start of a song's samples, 0 without one
  unsigned m_songVoices = 0;  // its voices, from 0 up
  uint32_t m_reverbSend = 0;  // EON, one bit per voice

  // The voices play() started within the last STARTED_LINES scanlines.
  static constexpr uint16_t STARTED_LINES = 6;
  uint32_t m_started = 0;
  uint32_t m_startedFrame = 0;
  uint16_t m_startedLine = 0;
};

} // namespace psxsplash
