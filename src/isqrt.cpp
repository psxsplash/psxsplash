#include "isqrt.hh"

#include <psyqo/soft-math.hh>

uint32_t psxsplash::isqrt(uint32_t v) { return psyqo::SoftMath::squareRoot(v); }
