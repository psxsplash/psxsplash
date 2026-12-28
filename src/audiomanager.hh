#pragma once

#include <stdint.h>

#include <psyqo/vector.hh>

#include "soundbank.hh"
#include "soundmath.hh"

namespace psxsplash {

class Camera;

// Clip slots: the scene's clips from 0, every loaded bank's in the slots left.
static constexpr int MAX_AUDIO_CLIPS = 128;
static constexpr uint8_t NO_BANK = 0xFF;

static constexpr int MAX_VOICES = 24;

static constexpr uint32_t SPU_RAM_START = 0x1010;
static constexpr uint32_t SPU_RAM_END = 0x80000;

// The samples of a playing song end here, just below the largest reverb work area (reverb.hh), so
// they are out of the way of any scene's reverb and clips are left the bytes from the bottom up.
static constexpr uint32_t SONG_CEILING = SPU_RAM_END - 0x18040;

static constexpr uint32_t DEFAULT_ADSR = 0x000A000F;

// The distances of a clip that has none of its own, 20.12: 2 m and 12 m at a GTE
// scaling of 100.
static constexpr uint16_t DEFAULT_NEAR = 82;
static constexpr uint16_t DEFAULT_FAR = 492;

struct AudioClip {
  uint32_t spuAddr;
  const char *name;  // a bank clip's, in its bank's name block
  uint16_t sampleRate;
  uint16_t nearRaw;  // Audio.PlayAt's distances, 20.12
  uint16_t farRaw;
  uint16_t generation;  // 0 for a scene clip (soundbank.hh, handles)
  uint8_t bank;         // NO_BANK for a scene clip
  bool loop : 1;
  bool loaded : 1;
  bool reverbSend : 1;  // voices playing this clip feed the reverb (EON)
};
static_assert(sizeof(void *) != 4 || sizeof(AudioClip) == 20, "MAX_AUDIO_CLIPS of these stay in RAM");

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
///   playAt(handle, object, at, params, camera) -> channel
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

  /// The distances Audio.PlayAt uses for a loaded clip when it is given none,
  /// 20.12. Far 0 leaves the defaults loadClip gave it.
  void setClipDistances(int clipIndex, uint16_t nearRaw, uint16_t farRaw) {
    if (!clipIsLoaded(clipIndex) || farRaw == 0) return;
    m_clips[clipIndex].nearRaw = nearRaw;
    m_clips[clipIndex].farRaw = farRaw;
  }

  /// A clip's full-volume and silence distances. False for an unknown handle.
  bool getClipDistances(int handle, int32_t &nearRaw, int32_t &farRaw) const {
    if (!clipIsLoaded(handle)) return false;
    const AudioClip &clip = m_clips[soundbank::handleSlot(handle)];
    nearRaw = clip.nearRaw;
    farRaw = clip.farRaw;
    return true;
  }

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

  /// How a sound with a place in the scene is heard. The radii are 20.12.
  struct PlaceParams {
    int32_t nearRaw;  // full volume up to here
    int32_t farRaw;   // silence from here on
    int volume;       // 0-128, the loudest it gets
    bool squared;     // falls off with the square between the two
    bool pan;         // left and right follow the camera
  };

  /// Play a clip from a place in the scene, as heard from the camera. With
  /// `follow`, `at` is read again every frame and has to last as long as the
  /// scene. Returns the channel, or -1 if full. A clip that does not loop is not
  /// played when it starts out of earshot (-1), one that loops goes on at volume 0.
  ///
  /// An object that is switched off or goes back to its spawn pool leaves its
  /// sounds behind: they play on from where it was (GameObject::setActive).
  int playAt(int handle, const psyqo::Vec3 &at, bool follow,
             const PlaceParams &params, Camera &camera);

  /// Move the source of a sound playAt started, also after detach.
  void attach(int channel, const psyqo::Vec3 &at, bool follow);

  /// Leave a sound at the volume it has now: it no longer follows anything.
  void detach(int channel);

  /// Sounds that follow `position` stay where it is now.
  static void leaveBehind(const psyqo::Vec3 &position) {
    if (s_following) stopFollowing(position);
  }

  /// Once per frame, with the camera in place: the volumes of placed sounds.
  void updatePlaced(Camera &camera) {
    if (s_following) updateFollowing(camera);
  }

  /// Set volume/pan on a playing channel. On a placed sound the volume is the
  /// loudest it gets, and the pan is not used.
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
  uint32_t ownVoices() const { return 0x00FFFFFFu & ~((1u << m_songVoices) - 1); }

  bool isOwnVoice(int channel) const {
    return channel >= static_cast<int>(m_songVoices) && channel < MAX_VOICES;
  }

  void silence(uint32_t voices);

  /// The voices started so recently that ENVX may still read 0.
  uint32_t justStarted();

  int start(int handle, uint16_t leftVol, uint16_t rightVol);

  /// Where a sound comes from, one per voice.
  struct Place {
    const psyqo::Vec3 *followed;  // or null for `at`
    psyqo::Vec3 at;
    soundmath::Range range;
    uint8_t volume;
    bool squared;
    bool pan;

    void from(const psyqo::Vec3 &source, bool follow) {
      at = source;
      followed = follow ? &source : nullptr;
    }
  };
  static void stopFollowing(const psyqo::Vec3 &position);
  void updateFollowing(Camera &camera);
  static bool placeVolumes(const Place &place, const soundmath::Listener &listener,
                           uint16_t &leftVol, uint16_t &rightVol);

  /// Convert 0-128 volume to hardware 0-0x3FFF (fixed-volume mode)
  static uint16_t volToHw(int v);

  int findBank(const char *name) const;
  void freeBanks();
  bool clipIsLoaded(int handle) const;
  bool upload(uint32_t addr, const uint8_t *adpcmData, uint32_t sizeBytes);

  AudioClip m_clips[MAX_AUDIO_CLIPS] = {};
  SoundBank m_banks[soundbank::kMaxBanks] = {};
  uint8_t m_voiceSlot[MAX_VOICES];  // clip slot each voice was last keyed with
  uint16_t m_generation = 0;
  uint32_t m_nextAddr = SPU_RAM_START;
  uint32_t m_ramEnd = SPU_RAM_END;
  uint32_t m_songAddr = 0;    // start of a song's samples, 0 without one
  unsigned m_songVoices = 0;  // its voices, from 0 up
  uint32_t m_reverbSend = 0;  // EON, one bit per voice

  // Static: there is one SPU, and GameObject::setActive has no manager at hand.
  static Place s_places[MAX_VOICES];
  static uint32_t s_placed;     // voices playAt started, s_places is theirs
  static uint32_t s_following;  // of those, the ones not detached
  // The voices silence() stopped and play() has not started since: free, though
  // ENVX is not 0 while they play the silent block.
  uint32_t m_stopped = 0;

  // The voices play() started within the last STARTED_LINES scanlines.
  static constexpr uint16_t STARTED_LINES = 6;
  uint32_t m_started = 0;
  uint32_t m_startedFrame = 0;
  uint16_t m_startedLine = 0;
};

} // namespace psxsplash
