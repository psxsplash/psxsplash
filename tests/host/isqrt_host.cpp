// Host definition of psxsplash::isqrt (src/math/isqrt.hh): the engine's goes through
// psyqo's GTE-based routine, which cannot run natively.
#include "math/isqrt.hh"

uint32_t psxsplash::isqrt(uint32_t v) {
    uint32_t r = 0;
    for (uint32_t bit = 1u << 30; bit; bit >>= 2) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
    }
    return r;
}
