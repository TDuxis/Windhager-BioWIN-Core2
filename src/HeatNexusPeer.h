#pragma once
#include <stdint.h>
#include <string.h>

namespace heatnexus {
struct PeerPath {
    enum class Kind { Menus, Menu, Metadata, Value };
    unsigned node = 0, function = 0, group = 0, member = 0;
    Kind kind = Kind::Menus;
};

inline bool pathNumber(const char*& input, unsigned& result) {
    if (*input < '0' || *input > '9') return false;
    result = 0;
    do {
        result = result * 10 + unsigned(*input++ - '0');
        if (result > 255) return false;
    } while (*input >= '0' && *input <= '9');
    return true;
}

inline bool parsePeerPath(const char* path, PeerPath& route) {
    constexpr char lookup[] = "/api/1.0/lookup/1/";
    constexpr char datapoint[] = "/api/1.0/datapoint/1/";
    const bool metadata = strncmp(path, lookup, sizeof lookup - 1) == 0;
    if (!metadata && strncmp(path, datapoint, sizeof datapoint - 1) != 0) return false;
    path += metadata ? sizeof lookup - 1 : sizeof datapoint - 1;
    if (!pathNumber(path, route.node) || !route.node || route.node > 127 ||
        *path++ != '/' || !pathNumber(path, route.function) ||
        (route.function != 0 && route.function != 32)) return false;
    if (!*path) {
        route.kind = PeerPath::Kind::Menus;
        return metadata;
    }
    if (*path++ != '/' || !pathNumber(path, route.group)) return false;
    if (!*path) {
        route.kind = PeerPath::Kind::Menu;
        return metadata;
    }
    if (*path++ != '/' || !pathNumber(path, route.member) || strcmp(path, "/0")) return false;
    route.kind = metadata ? PeerPath::Kind::Metadata : PeerPath::Kind::Value;
    return true;
}

struct ModulePoint {
    unsigned group, member, type, unitId;
    const char* name;
    const char* unit;
    int decimals;
};

constexpr ModulePoint mixerPoints[] = {
    {0, 0, 14, 1, "Außentemperatur", "°C", 2},
    {0, 2, 14, 1, "Vorlauftemperatur Ist", "°C", 2},
    {1, 2, 14, 1, "Vorlauftemperatur Soll", "°C", 2},
    {1, 20, 4, 0, "Heizkreispumpe", "", 0},
    {1, 21, 15, 4, "Mischer Stellwert", "%", 1},
};
constexpr ModulePoint bufferPoints[] = {
    {21, 65, 14, 1, "Puffer oben Temperatur", "°C", 2},
};
}
