#pragma once

#include <stdint.h>

#ifdef PSXSPLASH_PROFILER

#include <psyqo/bump-allocator.hh>
#include <psyqo/font.hh>
#include <psyqo/gpu.hh>
#include <psyqo/ordering-table.hh>

#include "../render/renderer.hh"

namespace psxsplash::debug {

enum ProfilerSection {
  PROFILER_ANIMATION,
  PROFILER_RENDERING,
  PROFILER_COLLISION,
  PROFILER_LUA,
  PROFILER_CONTROLS,
  PROFILER_NAVMESH,
  PROFILER_SECTION_COUNT,
};

class Profiler {
public:
  static Profiler& getInstance() {
    static Profiler instance;
    return instance;
  }

  void initialize(psyqo::Font<>* font = nullptr);
  void reset();
  void endFrame(uint32_t frameTime);

  void renderOT(Renderer::OT& ot,
                Renderer::Balloc& balloc);
  void renderText(psyqo::GPU& gpu);

  void setSectionTime(ProfilerSection section, uint32_t time) {
    if (section < PROFILER_SECTION_COUNT) {
      m_pendingSectionTimes[section] = time;
    }
  }

  // Last completed frame, gpu.now() units.
  uint32_t sectionTime(ProfilerSection section) const {
    return section < PROFILER_SECTION_COUNT ? m_sectionTimes[section] : 0;
  }
  uint32_t totalFrameTime() const { return m_totalFrameTime; }
  uint32_t otherTime() const { return m_otherTime; }

  // Hidden: renderOT/renderText draw nothing, so the perf map walk does not
  // measure the pie chart's own cost.
  void setHidden(bool hidden) { m_hidden = hidden; }

private:
  Profiler() = default;
  ~Profiler() = default;

  Profiler(const Profiler&) = delete;
  Profiler& operator=(const Profiler&) = delete;
  Profiler(Profiler&&) = delete;
  Profiler& operator=(Profiler&&) = delete;

  psyqo::Font<>* m_font = nullptr;
  bool m_registered = false;

  uint32_t m_sectionTimes[PROFILER_SECTION_COUNT] = {0};
  uint32_t m_pendingSectionTimes[PROFILER_SECTION_COUNT] = {0};
  uint32_t m_totalFrameTime = 0;
  uint32_t m_otherTime = 0;
  bool m_hidden = false;
};

} // namespace psxsplash::debug

#endif // PSXSPLASH_PROFILER
