#pragma once
#include <stdint.h>

struct Alarm { uint16_t code; uint32_t start, end; };
constexpr unsigned ALARM_CAPACITY = 64;

struct AlarmHistory {
    Alarm entries[ALARM_CAPACITY]{};
    uint32_t head = 0, count = 0;
    int32_t active = -1;
    bool dirty = false;

    const Alarm& newest(unsigned offset) const {
        return entries[(head + ALARM_CAPACITY - 1 - offset) % ALARM_CAPACITY];
    }

    void update(uint16_t code, uint32_t time) {
        if (active == code) return;
        if (active > 0 && count) {
            auto& previous = entries[(head + ALARM_CAPACITY - 1) % ALARM_CAPACITY];
            if (previous.code == active && !previous.end) {
                previous.end = time ? time : 1;
                dirty = true;
            }
        }
        active = code;
        if (code) {
            entries[head] = {code, time, 0};
            head = (head + 1) % ALARM_CAPACITY;
            if (count < ALARM_CAPACITY) ++count;
            dirty = true;
        }
    }
};
