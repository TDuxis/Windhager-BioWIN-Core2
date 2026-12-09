#pragma once
#include <stdio.h>
#include <stddef.h>
#include <math.h>
namespace heatnexus {
inline void formatValue(char* out, size_t size, float value) {
    if (!isfinite(value)) snprintf(out, size, "-.-");
    else snprintf(out, size, "%.2f", double(value));
}
}
