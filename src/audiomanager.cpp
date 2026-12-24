#include "audiomanager.hh"

#include "common/hardware/dma.h"
#include "common/hardware/spu.h"
#include <psyqo/gpu.hh>
#include <psyqo/kernel.hh>
#include <psyqo/spu.hh>
#include <psyqo/xprintf.h>

#include "keyon.hh"

namespace psxsplash {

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

  m_nextAddr = addr + alignedSize;
  return true;
}

int AudioManager::play(int clipIndex, int volume, int pan) {
  if (clipIndex < 0 || clipIndex >= MAX_AUDIO_CLIPS ||
      !m_clips[clipIndex].loaded) {
    return -1;
  }

  // A voice started a moment ago still reads 0: ENVX takes up to 7 samples to
  // leave it. The line counter wraps every 4 seconds, the frame counter does not.
  if (psyqoFrameCounter - m_startedFrame > 1 ||
      static_cast<uint16_t>(KeyOnTurn::hblanks() - m_startedLine) >= STARTED_LINES)
    m_started = 0;
  // From the top: a song takes its voices from 0 up, and one asked for in the
  // same script starts after this clip.
  int ch = MAX_VOICES - 1;
  while (ch >= static_cast<int>(m_songVoices) &&
         ((m_started >> ch & 1) || SPU_VOICES[ch].currentVolume != 0))
    ch--;
  if (ch < static_cast<int>(m_songVoices))
    return -1;

  const AudioClip &clip = m_clips[clipIndex];

  uint16_t vol = volToHw(volume);
  uint16_t leftVol = vol;
  uint16_t rightVol = vol;
  if (pan != 64) {
    int p = pan < 0 ? 0 : (pan > 127 ? 127 : pan);
    leftVol = (uint16_t)((uint32_t)vol * (127 - p) / 127);
    rightVol = (uint16_t)((uint32_t)vol * p / 127);
  }

  constexpr uint16_t DUMMY_SPU_ADDR = 0x1000;
  if (clip.loop) {
    SPU_VOICES[ch].sampleRepeatAddr = static_cast<uint16_t>(clip.spuAddr / 8);
  } else {
    SPU_VOICES[ch].sampleRepeatAddr = DUMMY_SPU_ADDR / 8;
  }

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
  const auto start = [ch, &clip, &config]() {
    psyqo::SPU::playADPCM(ch, clip.spuAddr, config, true);
  };
  if (m_songAddr) {
    KeyOnTurn::run(start);
  } else {
    start();
  }
  m_started |= 1u << ch;
  m_startedLine = KeyOnTurn::hblanks();
  m_startedFrame = psyqoFrameCounter;

  return ch;
}

void AudioManager::stopVoice(int channel) {
  if (channel < static_cast<int>(m_songVoices) || channel >= MAX_VOICES)
    return;
  silence(1u << channel);
}

void AudioManager::stopAll() { silence(ownVoices()); }

// silenceChannels keys the voices on, on a silent block.
void AudioManager::silence(uint32_t voices) {
  m_started &= ~voices;
  if (m_songAddr) {
    KeyOnTurn::run([voices]() { psyqo::SPU::silenceChannels(voices); });
  } else {
    psyqo::SPU::silenceChannels(voices);
  }
}

void AudioManager::setVoiceVolume(int channel, int volume, int pan) {
  if (channel < static_cast<int>(m_songVoices) || channel >= MAX_VOICES)
    return;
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

int AudioManager::getLoadedClipCount() const {
  int count = 0;
  for (int i = 0; i < MAX_AUDIO_CLIPS; i++) {
    if (m_clips[i].loaded)
      count++;
  }
  return count;
}

} // namespace psxsplash
