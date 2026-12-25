#include "audiomanager.hh"

#include "common/hardware/dma.h"
#include "common/hardware/spu.h"
#include <psyqo/gpu.hh>
#include <psyqo/kernel.hh>
#include <psyqo/spu.hh>
#include <psyqo/xprintf.h>

#include "camera.hh"
#include "keyon.hh"

namespace psxsplash {

AudioManager::Place AudioManager::s_places[MAX_VOICES];
uint32_t AudioManager::s_placed = 0;
uint32_t AudioManager::s_following = 0;

static uint8_t clampVolume(int v) {
  return static_cast<uint8_t>(v < 0 ? 0 : (v > 128 ? 128 : v));
}

uint16_t AudioManager::volToHw(int v) {
  if (v <= 0)
    return 0;
  if (v >= 128)
    return 0x3fff;
  return static_cast<uint16_t>((v * 0x3fff) / 128);
}

void AudioManager::initHardware() {
  psyqo::SPU::initialize();
  // initialize() keys every voice on (on its silent dummy block) and leaves
  // them there; with the ADSR at reset values each envelope then sits in
  // sustain, ENVX nonzero, so psyqo::SPU::getNextFreeChannel() finds no free
  // voice and play() returns -1 (the boot jingle stayed silent). Fastest
  // release, then key-off: the envelopes reach 0 within a couple of samples,
  // long before the first clip's DMA upload is done.
  for (int ch = 0; ch < MAX_VOICES; ch++) {
    SPU_VOICES[ch].adsrLo = 0;
    SPU_VOICES[ch].adsrHi = 0;
  }
  SPU_KEY_OFF_LOW = 0xffff;
  SPU_KEY_OFF_HIGH = 0x00ff;
}

void AudioManager::init() {
  // The SPU is running a song: only the other voices start over.
  if (m_songAddr) {
    stopAll();
    SPU_REVERB_EN_LOW = 0;
    SPU_REVERB_EN_HIGH = 0;
  } else {
    initHardware();
  }

  m_nextAddr = SPU_RAM_START;
  reserveTop(0);
  m_reverbSend = 0;
  s_placed = 0;
  s_following = 0;

  for (int i = 0; i < MAX_AUDIO_CLIPS; i++) {
    m_clips[i].loaded = false;
  }
}

void AudioManager::reset() {
  stopAll();
  for (int i = 0; i < MAX_AUDIO_CLIPS; i++) {
    m_clips[i].loaded = false;
  }
  m_nextAddr = SPU_RAM_START;
  reserveTop(0);
  m_reverbSend = 0;
  SPU_REVERB_EN_LOW = 0;
  SPU_REVERB_EN_HIGH = 0;
}

uint32_t AudioManager::reserveSong(unsigned voices, uint32_t bytes) {
  if (voices > MAX_VOICES || bytes > SONG_CEILING - SPU_RAM_START) return 0;
  const uint32_t addr = (SONG_CEILING - bytes) & ~63u;
  if (addr < getClipsEnd()) return 0;
  m_songAddr = addr;
  m_songVoices = voices;
  if (m_ramEnd > addr) m_ramEnd = addr;
  s_placed &= ownVoices();
  s_following &= ownVoices();
  m_stopped &= ownVoices();
  // Clips on these voices are cut, and their reverb send with them.
  m_reverbSend &= ownVoices();
  SPU_REVERB_EN_LOW = static_cast<uint16_t>(m_reverbSend);
  SPU_REVERB_EN_HIGH = static_cast<uint16_t>(m_reverbSend >> 16);
  return addr;
}

void AudioManager::releaseSong() {
  if (!m_songAddr) return;
  silence(0x00FFFFFFu & ~ownVoices());
  m_songAddr = 0;
  m_songVoices = 0;
}

bool AudioManager::loadClip(int clipIndex, const uint8_t *adpcmData,
                            uint32_t sizeBytes, uint16_t sampleRate,
                            bool loop, bool reverbSend) {
  if (clipIndex < 0 || clipIndex >= MAX_AUDIO_CLIPS)
    return false;
  if (!adpcmData || sizeBytes == 0)
    return false;

  // check for and skip VAG header if present
  if (sizeBytes >= 48) {
    const char *magic = reinterpret_cast<const char *>(adpcmData);
    if (magic[0] == 'V' && magic[1] == 'A' && magic[2] == 'G' &&
        magic[3] == 'p') {
      adpcmData += 48;
      sizeBytes -= 48;
    }
  }

  uint32_t addr = (m_nextAddr + 15) & ~15u;
  uint32_t alignedSize = (sizeBytes + 15) & ~15u;

  if (addr + alignedSize > m_ramEnd) {
    return false;
  }

  const uint8_t *src = adpcmData;
  uint32_t remaining = alignedSize;
  uint32_t dstAddr = addr;
  while (remaining > 0) {
    uint32_t bytesThisRound = (remaining > 65520u) ? 65520u : remaining;
    bytesThisRound &= ~15u; // 16-byte block alignment
    if (bytesThisRound == 0)
      break;

    psyqo::SPU::dmaWrite(dstAddr, src, bytesThisRound);

    while (DMA_CTRL[DMA_SPU].CHCR & (1 << 24)) {
    }

    src += bytesThisRound;
    dstAddr += bytesThisRound;
    remaining -= bytesThisRound;
  }

  SPU_CTRL &= ~(0b11 << 4);

  m_clips[clipIndex].spuAddr = addr;
  m_clips[clipIndex].size = sizeBytes;
  m_clips[clipIndex].sampleRate = sampleRate;
  m_clips[clipIndex].loop = loop;
  m_clips[clipIndex].loaded = true;
  m_clips[clipIndex].reverbSend = reverbSend;
  m_clips[clipIndex].nearRaw = DEFAULT_NEAR;
  m_clips[clipIndex].farRaw = DEFAULT_FAR;

  m_nextAddr = addr + alignedSize;
  return true;
}

int AudioManager::play(int clipIndex, int volume, int pan) {
  uint16_t vol = volToHw(volume);
  uint16_t leftVol = vol;
  uint16_t rightVol = vol;
  if (pan != 64) {
    int p = pan < 0 ? 0 : (pan > 127 ? 127 : pan);
    leftVol = (uint16_t)((uint32_t)vol * (127 - p) / 127);
    rightVol = (uint16_t)((uint32_t)vol * p / 127);
  }
  return start(clipIndex, leftVol, rightVol);
}

// A voice started a moment ago still reads 0: ENVX takes up to 7 samples to
// leave it. The line counter wraps every 4 seconds, the frame counter does not.
uint32_t AudioManager::justStarted() {
  if (psyqoFrameCounter - m_startedFrame > 1 ||
      static_cast<uint16_t>(KeyOnTurn::hblanks() - m_startedLine) >= STARTED_LINES)
    m_started = 0;
  return m_started;
}

int AudioManager::start(int clipIndex, uint16_t leftVol, uint16_t rightVol) {
  if (clipIndex < 0 || clipIndex >= MAX_AUDIO_CLIPS ||
      !m_clips[clipIndex].loaded) {
    return -1;
  }

  const uint32_t started = justStarted();
  // From the top: a song takes its voices from 0 up, and one asked for in the
  // same script starts after this clip.
  int ch = MAX_VOICES - 1;
  while (ch >= static_cast<int>(m_songVoices) &&
         ((started >> ch & 1) ||
          (!(m_stopped >> ch & 1) && SPU_VOICES[ch].currentVolume != 0)))
    ch--;
  if (ch < static_cast<int>(m_songVoices))
    return -1;

  const AudioClip &clip = m_clips[clipIndex];

  // Whatever played here before is over.
  s_placed &= ~(1u << ch);
  s_following &= ~(1u << ch);

  constexpr uint16_t DUMMY_SPU_ADDR = 0x1000;
  const uint16_t repeatAddr =
      static_cast<uint16_t>((clip.loop ? clip.spuAddr : DUMMY_SPU_ADDR) / 8);

  psyqo::SPU::ChannelPlaybackConfig config;
  config.sampleRate.value =
      static_cast<uint16_t>(((uint32_t)clip.sampleRate << 12) / 44100);
  config.volumeLeft = leftVol;
  config.volumeRight = rightVol;
  config.adsr = DEFAULT_ADSR;

  // Reverb send per voice, from the clip it plays (EON, kept in a shadow
  // rather than read back from the register).
  if (clip.reverbSend) m_reverbSend |= 1u << ch;
  else m_reverbSend &= ~(1u << ch);
  SPU_REVERB_EN_LOW = static_cast<uint16_t>(m_reverbSend);
  SPU_REVERB_EN_HIGH = static_cast<uint16_t>(m_reverbSend >> 16);

  // playADPCM keeps key-ons in a row from replacing each other. It does not
  // know about the ones of a song.
  const auto start = [ch, repeatAddr, &clip, &config]() {
    SPU_VOICES[ch].sampleRepeatAddr = repeatAddr;
    psyqo::SPU::playADPCM(ch, clip.spuAddr, config, true);
    // Again: a voice stopped a moment ago may not have read its silent block
    // before, whose loop start flag sets the address too. playADPCM waits for
    // that. The first write is for an interrupt that comes in between.
    SPU_VOICES[ch].sampleRepeatAddr = repeatAddr;
  };
  if (m_songAddr) {
    KeyOnTurn::run(start);
  } else {
    start();
  }
  m_stopped &= ~(1u << ch);
  m_started |= 1u << ch;
  m_startedLine = KeyOnTurn::hblanks();
  m_startedFrame = psyqoFrameCounter;

  return ch;
}

void AudioManager::stopVoice(int channel) {
  if (!isOwnVoice(channel))
    return;
  silence(1u << channel);
}

void AudioManager::stopAll() { silence(ownVoices()); }

// silenceChannels keys the voices on, on a silent block.
void AudioManager::silence(uint32_t voices) {
  m_started &= ~voices;
  s_placed &= ~voices;
  s_following &= ~voices;
  m_stopped |= voices;
  if (m_songAddr) {
    KeyOnTurn::run([voices]() { psyqo::SPU::silenceChannels(voices); });
  } else {
    psyqo::SPU::silenceChannels(voices);
  }
}

void AudioManager::setVoiceVolume(int channel, int volume, int pan) {
  if (!isOwnVoice(channel))
    return;
  if (s_placed >> channel & 1) {
    s_places[channel].volume = clampVolume(volume);
    if (s_following >> channel & 1)
      return;
  }
  uint16_t vol = volToHw(volume);
  if (pan == 64) {
    SPU_VOICES[channel].volumeLeft = vol;
    SPU_VOICES[channel].volumeRight = vol;
  } else {
    int p = pan < 0 ? 0 : (pan > 127 ? 127 : pan);
    SPU_VOICES[channel].volumeLeft =
        (uint16_t)((uint32_t)vol * (127 - p) / 127);
    SPU_VOICES[channel].volumeRight = (uint16_t)((uint32_t)vol * p / 127);
  }
}

static soundmath::Listener listenerOf(Camera &camera) {
  const psyqo::Vec3 &at = camera.GetPosition();
  // Row 0 of the world to view rotation is the camera's right.
  const auto &right = camera.GetRotation().vs[0];
  return {{at.x.raw(), at.y.raw(), at.z.raw()},
          {static_cast<int16_t>(right.x.raw()), static_cast<int16_t>(right.y.raw()),
           static_cast<int16_t>(right.z.raw())}};
}

int AudioManager::playAt(int clipIndex, const psyqo::Vec3 &at, bool follow,
                         const PlaceParams &params, Camera &camera) {
  if (clipIndex < 0 || clipIndex >= MAX_AUDIO_CLIPS)
    return -1;
  Place place;
  place.from(at, follow);
  place.range = soundmath::makeRange(params.nearRaw, params.farRaw);
  place.volume = clampVolume(params.volume);
  place.squared = params.squared;
  place.pan = params.pan;

  uint16_t leftVol, rightVol;
  if (!placeVolumes(place, listenerOf(camera), leftVol, rightVol) && !m_clips[clipIndex].loop)
    return -1;
  const int ch = start(clipIndex, leftVol, rightVol);
  if (ch < 0)
    return -1;
  s_places[ch] = place;
  s_placed |= 1u << ch;
  s_following |= 1u << ch;
  return ch;
}

void AudioManager::attach(int channel, const psyqo::Vec3 &at, bool follow) {
  if (!isOwnVoice(channel) || !(s_placed >> channel & 1))
    return;
  s_places[channel].from(at, follow);
  s_following |= 1u << channel;
}

void AudioManager::detach(int channel) {
  if (isOwnVoice(channel))
    s_following &= ~(1u << channel);
}

void AudioManager::stopFollowing(const psyqo::Vec3 &position) {
  for (uint32_t left = s_following, ch = 0; left; left >>= 1, ch++) {
    if ((left & 1) && s_places[ch].followed == &position)
      s_places[ch].from(position, false);
  }
}

bool AudioManager::placeVolumes(const Place &place, const soundmath::Listener &listener,
                                uint16_t &leftVol, uint16_t &rightVol) {
  const psyqo::Vec3 &from = place.followed ? *place.followed : place.at;
  const int32_t source[3] = {from.x.raw(), from.y.raw(), from.z.raw()};
  int32_t leftGain, rightGain;
  const bool heard = soundmath::gains(source, listener, place.range, place.squared,
                                      place.pan, leftGain, rightGain);
  const int32_t vol = volToHw(place.volume);
  leftVol = static_cast<uint16_t>((vol * leftGain) >> soundmath::ONE_BITS);
  rightVol = static_cast<uint16_t>((vol * rightGain) >> soundmath::ONE_BITS);
  return heard;
}

void AudioManager::updateFollowing(Camera &camera) {
  const uint32_t started = justStarted();
  const soundmath::Listener listener = listenerOf(camera);
  for (uint32_t left = s_following, ch = 0; left; left >>= 1, ch++) {
    if (!(left & 1))
      continue;
    // ENVX is the envelope, not the volume: 0 is the end of the clip, also for
    // a loop too far away to hear.
    if (!(started >> ch & 1) && SPU_VOICES[ch].currentVolume == 0) {
      s_placed &= ~(1u << ch);
      s_following &= ~(1u << ch);
      continue;
    }
    uint16_t leftVol, rightVol;
    placeVolumes(s_places[ch], listener, leftVol, rightVol);
    SPU_VOICES[ch].volumeLeft = leftVol;
    SPU_VOICES[ch].volumeRight = rightVol;
  }
}

int AudioManager::getLoadedClipCount() const {
  int count = 0;
  for (int i = 0; i < MAX_AUDIO_CLIPS; i++) {
    if (m_clips[i].loaded)
      count++;
  }
  return count;
}

} // namespace psxsplash
