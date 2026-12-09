#include "../src/HeatNexusModel.h"
#include <cassert>
#include <cstring>
int main() {
    char out[32];
    using heatnexus::formatValue;
    formatValue(out, sizeof out, 65.25f, true, 1000, 900);
    assert(!strcmp(out, "65.25"));
    formatValue(out, sizeof out, 0.0f, true, 1000, 900);
    assert(!strcmp(out, "0.00"));
    formatValue(out, sizeof out, 65.25f, false, 1000, 900);
    assert(!strcmp(out, "-.-"));
    formatValue(out, sizeof out, NAN, true, 1000, 900);
    assert(!strcmp(out, "-.-"));
    formatValue(out, sizeof out, 65.25f, true, 30100, 100);
    assert(!strcmp(out, "-.-"));
    formatValue(out, sizeof out, 65.25f, true, 10, UINT32_MAX-10);
    assert(!strcmp(out, "65.25"));
}
