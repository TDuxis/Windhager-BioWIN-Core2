#include "../src/HeatNexusModel.h"
#include <cassert>
#include <cstring>
int main() {
    char out[32];
    heatnexus::formatValue(out, sizeof out, 65.25f);
    assert(!strcmp(out, "65.25"));
    heatnexus::formatValue(out, sizeof out, 0.0f);
    assert(!strcmp(out, "0.00"));
    heatnexus::formatValue(out, sizeof out, NAN);
    assert(!strcmp(out, "-.-"));
}
