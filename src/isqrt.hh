#pragma once

#include <stdint.h>

namespace psxsplash {

// floor(sqrt(v)). The engine forwards to psyqo::SoftMath::squareRoot, which
// needs COP2 enabled; tests/host links a portable definition instead, so files
// built there can call it without pulling in psyqo.
uint32_t isqrt(uint32_t v);

}  // namespace psxsplash
