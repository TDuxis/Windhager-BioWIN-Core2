#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <math.h>

namespace heatnexus {
inline void formatValue(char* out, size_t size, float value, bool seen,
                        uint32_t now, uint32_t observed) {
    if (!seen || !isfinite(value) || uint32_t(now - observed) >= 30000)
        snprintf(out, size, "-.-");
    else
        snprintf(out, size, "%.2f", double(value));
}
}
