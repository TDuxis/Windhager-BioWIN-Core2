#pragma once
#include <stdio.h>
#include <stddef.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

namespace heatnexus {
enum class Source { Water, Flue, Power, Alarm, Phase, Clock, Nv, Feed, Pellets24h,
                    Coverage, PelletHeight, PelletLevel, BurnerState };

struct Datapoint {
    unsigned menu, group, member;
    Source source;
    uint8_t nvIndex;
    const char* name;
    int type, subtype, unitId;
    const char* unit;
    const char* min;
    const char* max;
    const char* step;
    int decimals;
    const char* choices;

    void oid(char* out, size_t size) const {
        snprintf(out, size, "/1/60/0/%u/%u/0", group, member);
    }
};

// Standard BioWIN OIDs come from the HeatNexus 1403/1415 datasets.
// Group 240 is local to this gateway for measurements without a matching Windhager OID.
constexpr Datapoint datapoints[] = {
    {155, 0, 7, Source::Water, 0, "Kesseltemperatur Ist",
        14, -1, 1, "°C", "-10.50", "95.50", "0.01", 2, nullptr},
    {155, 2, 0, Source::Alarm, 0, "Alarmcode",
        4, -1, 0, "", "0", "65535", "1", 0, nullptr},
    {155, 2, 1, Source::Phase, 0, "Betriebsphase",
        9, -1, 0, "", nullptr, nullptr, nullptr, 0, "[1,3,6,8,17]"},
    {156, 0, 8, Source::Nv, 0x26, "Rücklauftemperatur",
        13, -1, 1, "°C", "-273.1", "327.6", "0.1", 1, nullptr},
    {156, 0, 9, Source::Power, 0, "Kesselleistung",
        0, -1, 4, "%", "0", "100", "1", 1, nullptr},
    {156, 0, 11, Source::Flue, 0, "Abgastemperatur",
        13, -1, 1, "°C", "-274.0", "3276.7", "0.1", 1, nullptr},
    {156, 0, 45, Source::Nv, 0x1f, "Brennkammertemperatur",
        13, -1, 1, "°C", "-30.0", "1500.0", "1", 1, nullptr},
    {156, 1, 7, Source::Nv, 0x22, "Kesseltemperatur Soll",
        13, -1, 1, "°C", "-273.1", "327.6", "0.1", 1, nullptr},
    {156, 2, 80, Source::Nv, 0x1c, "Brennerstarts",
        4, -1, 0, "", "0", "65535", "1", 0, nullptr},
    {156, 2, 81, Source::Nv, 0x1b, "Betriebsstunden",
        4, -1, 5, "h", "0", "65535", "1", 0, nullptr},
    {156, 20, 61, Source::Nv, 0x30, "Laufzeit bis Reinigung",
        4, -1, 5, "h", "0", "65535", "1", 0, nullptr},
    {156, 23, 89, Source::Nv, 0x0f, "Saugzuggebläse Ist-Drehzahl",
        4, -1, 10, "U/min", "0", "3000", "1", 0, nullptr},
    {157, 2, 72, Source::Clock, 0, "Uhrzeit",
        4, -1, 21, "21", "00:00", "23:59", nullptr, 0, nullptr},
    {159, 240, 1, Source::Feed, 0, "Core2 Pelletsmatning",
        15, -1, 0, "kg/h", "0", "6553.4", "0.1", 1, nullptr},
    {159, 240, 2, Source::Pellets24h, 0, "Core2 Pelletsförbrukning 24 h",
        15, -1, 45, "kg", nullptr, nullptr, "0.001", 3, nullptr},
    {159, 240, 3, Source::Coverage, 0, "Core2 Datatäckning 24 h",
        0, -1, 4, "%", "0", "100", "1", 0, nullptr},
    {159, 240, 4, Source::PelletHeight, 0, "Core2 Pelletshöjd",
        4, -1, 0, "cm", "0", "55", "1", 0, nullptr},
    {159, 240, 5, Source::PelletLevel, 0, "Core2 Pelletsnivå",
        0, -1, 4, "%", "0", "100", "1", 0, nullptr},
    {159, 240, 6, Source::BurnerState, 0, "Core2 Brännarstatus",
        30, 9, 0, "", nullptr, nullptr, nullptr, 0, nullptr},
    {159, 240, 7, Source::Nv, 0x2d, "Core2 Återstående pelletsmängd",
        15, -1, 45, "kg", "0.0", "6553.4", "0.1", 1, nullptr},
};
constexpr unsigned menus[] = {155, 156, 157, 159};

inline const Datapoint* findDatapoint(const char* oid) {
    for (const auto& point : datapoints) {
        char candidate[24];
        point.oid(candidate, sizeof candidate);
        if (strcmp(candidate, oid) == 0) return &point;
    }
    return nullptr;
}

inline bool pollsNv(uint8_t index) {
    for (const auto& point : datapoints) {
        if (point.source == Source::Nv && point.nvIndex == index) return true;
    }
    return false;
}

inline unsigned menuCount(unsigned menu) {
    unsigned count = 0;
    for (const auto& point : datapoints) if (point.menu == menu) ++count;
    return count;
}

// Only translate PMX states whose meaning matches an InfoWIN phase.
inline int infoWinPhase(int burnerCode) {
    switch (burnerCode) {
        case 0x0800: return 1; // Self-test
        case 0x0100: return 3; // Standby
        case 0x0300: case 0x0301: case 0x0302: return 6; // Ignition
        case 0x0502: case 0x0503: return 8; // Modulation (0503 seen on BioWIN 3.22 at partial load)
        case 0x0611: return 17; // Burnout
        default: return -1;
    }
}

inline void formatValue(char* out, size_t size, double value, int decimals = 2) {
    if (!isfinite(value)) snprintf(out, size, "-.-");
    else snprintf(out, size, "%.*f", decimals, value);
}
}
