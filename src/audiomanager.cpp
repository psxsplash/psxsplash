#include "audiomanager.hh"

#include "common/hardware/dma.h"
#include "common/hardware/spu.h"
#include <psyqo/gpu.hh>
#include <psyqo/kernel.hh>
#include <psyqo/spu.hh>
#include <psyqo/alloc.h>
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

  freeBanks();
  for (int i = 0; i < MAX_AUDIO_CLIPS; i++) {
    m_clips[i].loaded = false;
  }
  for (int i = 0; i < MAX_VOICES; i++) m_voiceSlot[i] = 0xFF;
}

void AudioManager::freeBanks() {
  for (int b = 0; b < soundbank::kMaxBanks; b++) {
    if (m_banks[b].used && m_banks[b].names) psyqo_free(m_banks[b].names);
    m_banks[b].used = false;
    m_banks[b].names = nullptr;
  }
  for (int i = 0; i < MAX_AUDIO_CLIPS; i++) {
    if (m_clips[i].bank != NO_BANK) {
      m_clips[i].loaded = false;
      m_clips[i].bank = NO_BANK;
    }
  }
}

void AudioManager::reset() {
  stopAll();
  freeBanks();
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

  // A VAG header, if there is one, is skipped.
  uint32_t skip = soundbank::adpcmOffset(adpcmData, sizeBytes);
  adpcmData += skip;
  sizeBytes -= skip;

  uint32_t addr = (m_nextAddr + 15) & ~15u;
  uint32_t alignedSize = (sizeBytes + 15) & ~15u;

  if (addr + alignedSize > m_ramEnd) {
    return false;
  }
  // The scene's clips come first: from here on banks may sit above them.
  if (getClipsEnd() != m_nextAddr) {
    return false;
  }

  upload(addr, adpcmData, sizeBytes);

  m_clips[clipIndex].spuAddr = addr;
  m_clips[clipIndex].size = sizeBytes;
  m_clips[clipIndex].sampleRate = sampleRate;
  m_clips[clipIndex].loop = loop;
  m_clips[clipIndex].loaded = true;
  m_clips[clipIndex].reverbSend = reverbSend;
  m_clips[clipIndex].nearRaw = DEFAULT_NEAR;
  m_clips[clipIndex].farRaw = DEFAULT_FAR;
  m_clips[clipIndex].bank = NO_BANK;
  m_clips[clipIndex].generation = 0;
  m_clips[clipIndex].name = nullptr;

  m_nextAddr = addr + alignedSize;
  return true;
}

bool AudioManager::upload(uint32_t addr, const uint8_t *adpcmData, uint32_t sizeBytes) {
  uint32_t alignedSize = (sizeBytes + 15) & ~15u;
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
  return true;
}

bool AudioManager::clipIsLoaded(int handle) const {
  if (handle < 0) return false;
  int slot = soundbank::handleSlot(handle);
  if (slot >= MAX_AUDIO_CLIPS) return false;
  const AudioClip &c = m_clips[slot];
  return c.loaded && c.generation == soundbank::handleGeneration(handle);
}

uint32_t AudioManager::getClipsEnd() const {
  uint32_t end = m_nextAddr;
  for (int b = 0; b < soundbank::kMaxBanks; b++) {
    const SoundBank &bank = m_banks[b];
    if (bank.used && bank.spuAddr + bank.spuBytes > end) end = bank.spuAddr + bank.spuBytes;
  }
  return end;
}

uint32_t AudioManager::getUsedSPURam() const {
  uint32_t used = m_nextAddr - SPU_RAM_START;
  for (int b = 0; b < soundbank::kMaxBanks; b++)
    if (m_banks[b].used) used += m_banks[b].spuBytes;
  return used;
}

static bool sameName(const char *a, const char *b) {
  while (*a && *a == *b) {
    a++;
    b++;
  }
  return *a == *b;
}

int AudioManager::findBank(const char *name) const {
  char key[soundbank::kNameMax + 1];
  if (!soundbank::bankName(name, key)) return -1;
  for (int b = 0; b < soundbank::kMaxBanks; b++)
    if (m_banks[b].used && sameName(m_banks[b].name, key)) return b;
  return -1;
}

int AudioManager::findBankClip(const char *bank, const char *clip) const {
  if (!clip) return -1;
  int only = -1;
  if (bank) {
    only = findBank(bank);
    if (only < 0) return -1;
  }
  // Banks in the order of their slots, which is the order they were loaded in
  // only until one is unloaded: a clip name two banks share is best asked for
  // with its bank.
  for (int i = 0; i < MAX_AUDIO_CLIPS; i++) {
    const AudioClip &c = m_clips[i];
    if (!c.loaded || c.bank == NO_BANK || !c.name) continue;
    if (only >= 0 && c.bank != only) continue;
    if (sameName(c.name, clip)) return soundbank::handle(i, c.generation);
  }
  return -1;
}

AudioManager::BankResult AudioManager::loadBank(const char *name, const uint8_t *file, uint32_t size,
                                                uint32_t ceiling) {
  if (findBank(name) >= 0) return BankResult::AlreadyLoaded;
  char key[soundbank::kNameMax + 1];
  soundbank::Bank bank;
  if (!soundbank::bankName(name, key) || !bank.parse(file, size)) return BankResult::BadFile;

  int b = 0;
  while (b < soundbank::kMaxBanks && m_banks[b].used) b++;
  if (b == soundbank::kMaxBanks) return BankResult::NoSlot;

  int freeSlots = 0;
  for (int i = 0; i < MAX_AUDIO_CLIPS; i++)
    if (!m_clips[i].loaded) freeSlots++;
  if (freeSlots < bank.clipCount) return BankResult::NoClipSlots;

  soundbank::Span used[soundbank::kMaxBanks];
  int count = 0;
  for (int k = 0; k < soundbank::kMaxBanks; k++)
    if (m_banks[k].used) used[count++] = {m_banks[k].spuAddr, m_banks[k].spuBytes};
  uint32_t limit = ceiling < m_ramEnd ? ceiling : m_ramEnd;
  uint32_t addr = soundbank::firstFit(used, count, bank.spuTotal, m_nextAddr, limit);
  if (!addr) return BankResult::NoRoom;

  char *names = static_cast<char *>(psyqo_malloc(bank.namesTotal));
  if (!names) return BankResult::NoMemory;

  SoundBank &sb = m_banks[b];
  int n = 0;
  for (; key[n]; n++) sb.name[n] = key[n];
  sb.name[n] = 0;
  sb.spuAddr = addr;
  sb.spuBytes = bank.spuTotal;
  sb.names = names;
  sb.used = true;

  m_generation = soundbank::nextGeneration(m_generation);
  soundbank::Bank::Cursor cur = bank.begin();
  char *nameOut = names;
  int slot = 0;
  for (uint16_t i = 0; i < bank.clipCount; i++) {
    soundbank::Clip clip = bank.next(cur);
    while (m_clips[slot].loaded) slot++;
    uint32_t skip = soundbank::adpcmOffset(clip.data, clip.size);
    uint32_t bytes = clip.size - skip;
    upload(addr, clip.data + skip, bytes);

    AudioClip &c = m_clips[slot];
    c.spuAddr = addr;
    c.size = bytes;
    c.sampleRate = clip.sampleRate;
    c.loop = clip.loop;
    c.loaded = true;
    c.reverbSend = (clip.flags & 1) != 0;
    c.nearRaw = DEFAULT_NEAR;
    c.farRaw = DEFAULT_FAR;
    c.bank = static_cast<uint8_t>(b);
    c.generation = m_generation;
    c.name = nameOut;
    for (uint8_t k = 0; k < clip.nameLen; k++) *nameOut++ = static_cast<char>(clip.name[k]);
    *nameOut++ = 0;

    addr += (bytes + 15) & ~15u;
  }
  return BankResult::Loaded;
}

bool AudioManager::unloadBank(const char *name) {
  int b = findBank(name);
  if (b < 0) return false;
  // Voices still playing out of its sound RAM stop before anything else can be
  // uploaded there.
  uint32_t voices = 0;
  for (int ch = 0; ch < MAX_VOICES; ch++) {
    uint8_t slot = m_voiceSlot[ch];
    if (slot < MAX_AUDIO_CLIPS && m_clips[slot].loaded && m_clips[slot].bank == b) {
      voices |= 1u << ch;
      m_voiceSlot[ch] = 0xFF;
    }
  }
  // A voice a song took since is the song's.
  voices &= ownVoices();
  if (voices) silence(voices);
  for (int i = 0; i < MAX_AUDIO_CLIPS; i++) {
    if (m_clips[i].bank == b) {
      m_clips[i].loaded = false;
      m_clips[i].bank = NO_BANK;
    }
  }
  psyqo_free(m_banks[b].names);
  m_banks[b].names = nullptr;
  m_banks[b].used = false;
  return true;
}

int AudioManager::play(int handle, int volume, int pan) {
  uint16_t vol = volToHw(volume);
  uint16_t leftVol = vol;
  uint16_t rightVol = vol;
  if (pan != 64) {
    int p = pan < 0 ? 0 : (pan > 127 ? 127 : pan);
    leftVol = (uint16_t)((uint32_t)vol * (127 - p) / 127);
    rightVol = (uint16_t)((uint32_t)vol * p / 127);
  }
  return start(handle, leftVol, rightVol);
}

// A voice started a moment ago still reads 0: ENVX takes up to 7 samples to
// leave it. The line counter wraps every 4 seconds, the frame counter does not.
uint32_t AudioManager::justStarted() {
  if (psyqoFrameCounter - m_startedFrame > 1 ||
      static_cast<uint16_t>(KeyOnTurn::hblanks() - m_startedLine) >= STARTED_LINES)
    m_started = 0;
  return m_started;
}

int AudioManager::start(int handle, uint16_t leftVol, uint16_t rightVol) {
  if (!clipIsLoaded(handle)) {
    return -1;
  }
  const int clipIndex = soundbank::handleSlot(handle);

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
  m_voiceSlot[ch] = static_cast<uint8_t>(clipIndex);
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

int AudioManager::playAt(int handle, const psyqo::Vec3 &at, bool follow,
                         const PlaceParams &params, Camera &camera) {
  if (!clipIsLoaded(handle))
    return -1;
  Place place;
  place.from(at, follow);
  place.range = soundmath::makeRange(params.nearRaw, params.farRaw);
  place.volume = clampVolume(params.volume);
  place.squared = params.squared;
  place.pan = params.pan;

  uint16_t leftVol, rightVol;
  if (!placeVolumes(place, listenerOf(camera), leftVol, rightVol) && !m_clips[soundbank::handleSlot(handle)].loop)
    return -1;
  const int ch = start(handle, leftVol, rightVol);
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
