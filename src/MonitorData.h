#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <time.h>
#include "Errors.h"

struct Alarm { uint16_t code; uint32_t start, end; };
constexpr unsigned ALARM_CAPACITY = 64;

inline void stamp(char* buffer, size_t size, uint32_t seconds) {
    time_t epoch = seconds;
    tm local;
    if (seconds <= 1 || !localtime_r(&epoch, &local)) {
        snprintf(buffer, size, "Tid okand");
        return;
    }
    strftime(buffer, size, "%d/%m %H:%M", &local);
}

inline void alarmText(char* buffer, size_t size, int code) {
    const auto* error = code >= 0 ? errorInfo(code) : nullptr;
    if (error) snprintf(buffer, size, "%s %03d %s", error->type, code, error->text);
    else snprintf(buffer, size, "Ravarde %d (0x%04X)", code, unsigned(code));
}

struct MonitorData {
    float water, flue, power, feed, pellets;
    unsigned coverage;
    int alarm;
    const char* txStatus;
    const char* clockStatus;
    const char* storageStatus;
    const char* version;
    const char* buildDate;
    char state[24], time[9], boilerTime[9], ssid[33];
    bool wifi, lon, ntp, storage, clockVerified;
    uint32_t goodFrames, badFrames, sentFrames;
    unsigned alarmCount;
    Alarm alarms[ALARM_CAPACITY]; // Newest first.
};
