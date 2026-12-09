#pragma once
#include "BioWin.h"
#include <stdio.h>

namespace biowin {
// PMX_state codes documented in windhager-tools. The combined Kesselstatus is a separate NV.
inline const char* burnerState(uint16_t code) {
    switch (code) {
        case 0x0100: return "Standby";
        case 0x0200: return "Startförberedelse";
        case 0x0300: case 0x0301: case 0x0302: return "Tändning";
        case 0x0400: return "Uppeldning";
        case 0x0501: return "Full effekt";
        case 0x0502: return "Modulering";
        case 0x0600: case 0x0601: return "Eftergång";
        case 0x0611: return "Utbränd";
        case 0x0800: return "Self-test"; // Observed on BioWIN 3.22 with InfoWIN 2.50.
        default: return nullptr;
    }
}

inline bool formatBurnerState(char* output, size_t capacity, uint16_t code) {
    if (const char* label = burnerState(code)) {
        snprintf(output, capacity, "%s", label);
    } else if ((code & 0xff00) == 0x0500) {
        // The published 0x05 phase covers both full load and modulation.
        snprintf(output, capacity, "Effektdrift (%04X)", unsigned(code));
    } else {
        return false;
    }
    return true;
}

enum class NvType { Raw, Time, Count, CentiC, Kelvin, Level, Percent, Rpm, Mass, Feed,
                    Hours, Switch, BurnerState, Alarm };

struct Parameter {
    uint8_t index;
    const char* name;
    NvType type;
};

// LonScan 0.4.2 Windhager XIF for program ID 90010014030A0551. Index 0x0C is absent.
constexpr Parameter bioWin322Parameters[] = {
    {0x00, "Objektbegäran (nviRequest)", NvType::Raw},
    {0x01, "Objektstatus (nvoStatus)", NvType::Raw},
    {0x02, "Tidssättning (nviTimeSet)", NvType::Time},
    {0x03, "Filkatalog (nvoFileDirectory)", NvType::Raw},
    {0x04, "Pannans tid (nvoTime)", NvType::Time},
    {0x05, "Larmkod (nvoError)", NvType::Alarm},
    {0x06, "nvoWvEnergyHold", NvType::Percent},
    {0x07, "nvoBwEnergyHold", NvType::Percent},
    {0x08, "Driftläge grupp 1 (nviWE_ModeGp1)", NvType::Raw},
    {0x09, "Driftläge grupp 3 (nviWE_ModeGp3)", NvType::Raw},
    {0x0a, "EH_m", NvType::Raw},
    {0x0b, "Temperaturbörvärde (WET_nviTsoll)", NvType::CentiC},
    {0x0d, "Temperaturärvärde (WET_nvoTist)", NvType::CentiC},
    {0x0e, "Fläktbörvärde, ingång (GB_nviNsoll)", NvType::Rpm},
    {0x0f, "Fläktvarvtal (GB_nvoNist)", NvType::Rpm},
    {0x10, "Fläktbörvärde, utgång (GB_nvoNsoll)", NvType::Rpm},
    {0x11, "GB_m", NvType::Raw},
    {0x12, "Pelletsmatning, börvärde (FS_nviMsoll)", NvType::Feed},
    {0x13, "Pelletsräknare (FS_ioMsum)", NvType::Count},
    {0x14, "Beräknad pelletsmatning (FS_nviMfoerder)", NvType::Feed},
    {0x15, "FS_nciCO2", NvType::Raw},
    {0x16, "Effektbörvärde (PMX_nviLstg)", NvType::Level},
    {0x17, "Aktuell effekt (PMX_nvoLstg)", NvType::Level},
    {0x18, "Medeleffekt (PMX_PwrAvg)", NvType::Level},
    {0x19, "Beräknad temperatur (PMX_avgTb_Tk)", NvType::Kelvin},
    {0x1a, "Brännarstatus (PMX_state)", NvType::BurnerState},
    {0x1b, "Drifttimmar (PMX_eeBetrStd)", NvType::Hours},
    {0x1c, "Antal tändningar (PMX_eeNbrAnhz)", NvType::Count},
    {0x1d, "PMX_CntShort", NvType::Raw},
    {0x1e, "PMX_CntLong", NvType::Raw},
    {0x1f, "Brännkammartemperatur (NIC_nvoValue)", NvType::Kelvin},
    {0x20, "Temperatur i styrpanelen (NIC_nvoTboard)", NvType::CentiC},
    {0x21, "Brännkammartemperatur, medel (NIC_nvoAvgVal)", NvType::Kelvin},
    {0x22, "Pannans temperaturbörvärde (TK_nviSetP)", NvType::CentiC},
    {0x23, "Pannans regulatorutgång (TK_nvoPID)", NvType::Percent},
    {0x24, "Panntemperatur (TK_nvoTemp)", NvType::CentiC},
    {0x25, "Externt temperaturbörvärde (TK_nviExtSetP)", NvType::CentiC},
    {0x26, "Returtemperatur (TK_nvoRist)", NvType::CentiC},
    {0x27, "Panntemperatur, medel (TK_nvoAvgVal)", NvType::CentiC},
    {0x28, "Rökgastemperatur, börvärde (RG_nviSetP)", NvType::Kelvin},
    {0x29, "Rökgasregulatorns utgång (RG_nvoPID)", NvType::Percent},
    {0x2a, "Rökgastemperatur (RG_nvoTemp)", NvType::Kelvin},
    {0x2b, "PZS_nciSys", NvType::Raw},
    {0x2c, "Pelletstillförselns status (PZS_status)", NvType::Raw},
    {0x2d, "Återstående pelletsmängd (PZS_Restmenge)", NvType::Mass},
    {0x2e, "RO_nvoCount", NvType::Count},
    {0x2f, "EXT_m", NvType::Raw},
    {0x30, "Tid till rengöring (FWN_nviRunTm2Cln)", NvType::Hours},
    {0x31, "FMx_mode", NvType::Raw},
    {0x32, "FMx_status", NvType::Raw},
    {0x33, "WVF_nvoFBflag", NvType::Switch},
};
constexpr unsigned PARAMETER_COUNT = sizeof bioWin322Parameters / sizeof *bioWin322Parameters;

struct ParameterValue {
    uint32_t receivedAt = 0;
    uint8_t length = 0;
    uint8_t data[31]{};

    bool fresh(uint32_t now) const { return length && now - receivedAt < 180000; }
};

struct ParameterNumber {
    double value;
    const char* unit;
    bool integral;
};

struct Parameters {
    ParameterValue values[PARAMETER_COUNT];

    void observe(const lon::Message& message, uint32_t now) {
        if (message.kind != lon::Kind::FetchReply || !message.len ||
            message.len > sizeof values[0].data) return;
        for (unsigned i = 0; i < PARAMETER_COUNT; ++i) {
            if (bioWin322Parameters[i].index != message.key) continue;
            auto& value = values[i];
            value.receivedAt = now;
            value.length = message.len;
            memcpy(value.data, message.data, message.len);
            return;
        }
    }

    template<class Include>
    int nextRead(unsigned start, uint32_t now, Include include) const {
        unsigned first = 0;
        while (first < PARAMETER_COUNT && bioWin322Parameters[first].index < start) ++first;
        for (unsigned offset = 0; offset < PARAMETER_COUNT; ++offset) {
            const unsigned i = (first + offset) % PARAMETER_COUNT;
            const uint8_t index = bioWin322Parameters[i].index;
            if (include(index) && !values[i].fresh(now)) return index;
        }
        return -1;
    }

    int nextRead(unsigned start, uint32_t now) const {
        return nextRead(start, now, [](uint8_t) { return true; });
    }

    ParameterNumber number(uint8_t index, uint32_t now) const;
};

inline ParameterNumber parameterNumber(NvType type, const ParameterValue& v) {
    if (v.length == 1 && type == NvType::Level && v.data[0] <= 200)
        return {v.data[0] / 2.0, " %", false};
    if (v.length == 2) {
        const uint16_t value = lon::be(v.data);
        switch (type) {
            case NvType::Count: if (value != 0xffff) return {double(value), "", true}; break;
            case NvType::Alarm: return {value == 0xffff ? 0.0 : double(value), "", true};
            case NvType::CentiC:
                if (value != 0x7fff) return {int16_t(value) / 100.0, " °C", false};
                break;
            case NvType::Kelvin:
                if (value != 0x7fff && value != 0xffff) return {value / 10.0 - 273.15, " °C", false};
                break;
            case NvType::Percent:
                if (value != 0x7fff) return {int16_t(value) / 200.0, " %", false};
                break;
            case NvType::Rpm: if (value != 0xffff) return {double(value), " r/min", true}; break;
            case NvType::Mass: if (value != 0xffff) return {value / 10.0, " kg", false}; break;
            case NvType::Feed: if (value != 0xffff) return {value / 10.0, " kg/h", false}; break;
            case NvType::Hours: if (value != 0xffff) return {double(value), " h", true}; break;
            default: break;
        }
    }
    return {0, nullptr, false};
}

inline ParameterNumber Parameters::number(uint8_t index, uint32_t now) const {
    for (unsigned i = 0; i < PARAMETER_COUNT; ++i) {
        const auto& parameter = bioWin322Parameters[i];
        if (parameter.index == index && values[i].fresh(now))
            return parameterNumber(parameter.type, values[i]);
    }
    return {0, nullptr, false};
}

inline void formatParameter(char* output, size_t capacity, NvType type, const ParameterValue& v) {
    if (!capacity) return;
    output[0] = 0;
    const auto number = parameterNumber(type, v);
    if (number.unit) {
        snprintf(output, capacity, number.integral ? "%.0f%s" : "%.1f%s", number.value, number.unit);
        return;
    }
    if (v.length == 7 && type == NvType::Time && validClock(v.data, v.length)) {
        snprintf(output, capacity, "%04u-%02u-%02u %02u:%02u:%02u", unsigned(lon::be(v.data)),
                 unsigned(v.data[2]), unsigned(v.data[3]), unsigned(v.data[4]),
                 unsigned(v.data[5]), unsigned(v.data[6]));
        return;
    }
    if (v.length == 2 && type == NvType::Switch && v.data[1] <= 1 && v.data[0] <= 200) {
        snprintf(output, capacity, "%s (%.1f %%)", v.data[1] ? "På" : "Av", v.data[0] / 2.0);
        return;
    }
    if (v.length == 2 && type == NvType::BurnerState &&
        formatBurnerState(output, capacity, lon::be(v.data))) return;
    for (size_t i = 0; i < v.length && 2 * i + 2 < capacity; ++i) {
        snprintf(output + 2 * i, capacity - 2 * i, "%02X", unsigned(v.data[i]));
    }
}
}
