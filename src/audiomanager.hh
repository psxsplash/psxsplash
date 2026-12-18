#pragma once

#include <stdint.h>

#include "soundbank.hh"

namespace psxsplash {

// Clip slots: the scene's clips from 0, every loaded bank's in the slots left.
static constexpr int MAX_AUDIO_CLIPS = 128;
static constexpr uint8_t NO_BANK = 0xFF;

static constexpr int MAX_VOICES = 24;

static constexpr uint32_t SPU_RAM_START = 0x1010;
static constexpr uint32_t SPU_RAM_END = 0x80000;

static constexpr uint32_t DEFAULT_ADSR = 0x000A000F;

struct AudioClip {
  uint32_t spuAddr;
  uint32_t size;
  uint16_t sampleRate;
  bool loop;
  bool loaded;
  bool reverbSend;  // voices playing this clip feed the reverb (EON)
  uint8_t bank;     // NO_BANK for a scene clip
  uint8_t generation;  // 0 for a scene clip (soundbank.hh, handles)
  const char *name;    // a bank clip's, in its bank's name block
};

struct SoundBank {
  char name[soundbank::kNameMax + 1];
  uint32_t spuAddr;
  uint32_t spuBytes;
  char *names;  // the clip names, psyqo_malloc'd
  bool used;
};

/// Manages SPU voices and audio clip playback.
///
///   init()
///   loadClip(index, data, size, rate, loop) -> bool
///   play(handle)                            -> channel
///   play(handle, volume, pan)               -> channel
///   loadBank / unloadBank / findBankClip    (named sample banks, soundbank.hh)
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
  void reserveTop(uint32_t bytes) { m_ramEnd = SPU_RAM_END - bytes; }

  // Top of the loaded clips, banks included: the reverb work area must start
  // at or above it.
  uint32_t getClipsEnd() const;

  enum class BankResult { Loaded, AlreadyLoaded, BadFile, NoSlot, NoClipSlots, NoRoom, NoMemory };

  /// Uploads a .SPB (soundbank.hh) as bank `name`, in sound RAM below
  /// `ceiling` and the scene's reverb reservation. Nothing is uploaded unless
  /// all of it fits.
  BankResult loadBank(const char *name, const uint8_t *file, uint32_t size, uint32_t ceiling);

  /// Stops the voices playing the bank's clips and frees its sound RAM and
  /// slots. False when no bank of that name is loaded.
  bool unloadBank(const char *name);

  bool isBankLoaded(const char *name) const { return findBank(name) >= 0; }

  /// Handle of clip `clip` in bank `bank`, or in the first loaded bank that
  /// has one when `bank` is null; -1 when none does.
  int findBankClip(const char *bank, const char *clip) const;

  /// Play a clip by handle (a scene clip's handle is its index). Returns
  /// channel (0-23), or -1 if full or the handle names no loaded clip.
  /// Volume: 0-128 (128=max). Pan: 0 (left) to 127 (right), 64 = center.
  int play(int handle, int volume = 128, int pan = 64);

  /// Stop a specific channel
  void stopVoice(int channel);

  /// Stop all playing channels
  void stopAll();

  /// Set volume/pan on a playing channel
  void setVoiceVolume(int channel, int volume, int pan = 64);

  /// Get total SPU RAM used by loaded clips, banks included
  uint32_t getUsedSPURam() const;

  /// Get total SPU RAM available
  uint32_t getTotalSPURam() const { return SPU_RAM_END - SPU_RAM_START; }

  /// Get number of loaded clips
  int getLoadedClipCount() const;

  /// Reset all clips and free SPU RAM
  void reset();

private:
  /// Convert 0-128 volume to hardware 0-0x3FFF (fixed-volume mode)
  static uint16_t volToHw(int v);

  int findBank(const char *name) const;
  void freeBanks();
  bool clipIsLoaded(int handle) const;
  bool upload(uint32_t addr, const uint8_t *adpcmData, uint32_t sizeBytes);

  AudioClip m_clips[MAX_AUDIO_CLIPS] = {};
  SoundBank m_banks[soundbank::kMaxBanks] = {};
  uint8_t m_voiceSlot[MAX_VOICES];  // clip slot each voice was last keyed with
  uint8_t m_generation = 0;
  uint32_t m_nextAddr = SPU_RAM_START;
  uint32_t m_ramEnd = SPU_RAM_END;
  uint32_t m_reverbSend = 0;  // EON, one bit per voice
};

} // namespace psxsplash
