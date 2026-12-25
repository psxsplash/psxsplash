#pragma once

#include <stdint.h>

#include <psyqo/kernel.hh>

#include "common/hardware/counters.h"

namespace psxsplash {

/// The SPU looks at its key-on registers every 1536 cycles, and a write before that replaces the one it
/// has not seen yet. While a song plays, its interrupt and the clips both write them: each notes the
/// hblank it wrote at, and the other stays off the registers for the two hblanks after.
class KeyOnTurn {
  public:
    static bool taken() { return static_cast<uint16_t>(hblanks() - s_line) < 2; }
    static void note() { s_line = hblanks(); }

    /// Runs `write` in a turn of its own. For the main thread.
    template <typename F>
    static void run(F&& write) {
        psyqo::Kernel::fastEnterCriticalSection();
        while (taken()) {
            // The song's interrupt may come in between, and then this waits for that one too.
            psyqo::Kernel::fastLeaveCriticalSection();
            psyqo::Kernel::fastEnterCriticalSection();
        }
        write();
        note();
        psyqo::Kernel::fastLeaveCriticalSection();
    }

    static uint16_t hblanks() {
        uint16_t v;
        do {
            v = COUNTERS[1].value;
        } while (v != COUNTERS[1].value);
        return v;
    }

  private:
    static inline volatile uint16_t s_line = 0;
};

}  // namespace psxsplash
