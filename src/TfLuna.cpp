#include "TfLuna.h"
#include <string.h>

namespace {
constexpr uint8_t Header = 0x59;

uint16_t littleEndian(const uint8_t* bytes) {
    return uint16_t(bytes[0]) | (uint16_t(bytes[1]) << 8);
}
}

bool TfLuna::receive(uint8_t byte, uint32_t now) {
    if (used < 2 && byte != Header) {
        used = 0;
        return false;
    }
    frame[used++] = byte;
    if (used < sizeof frame) return false;

    uint8_t checksum = 0;
    for (size_t i = 0; i + 1 < sizeof frame; ++i) checksum += frame[i];
    if (checksum == frame[sizeof frame - 1]) {
        last.distanceCm = littleEndian(frame + 2);
        last.strength = littleEndian(frame + 4);
        last.temperatureC = littleEndian(frame + 6) / 8.0f - 256.0f;
        last.updatedAt = now;
        last.connected = true;
        used = 0;
        return true;
    }

    // A real header can overlap a corrupt frame. Keep the earliest possible start.
    for (size_t start = 1; start + 1 < sizeof frame; ++start) {
        if (frame[start] != Header || frame[start + 1] != Header) continue;
        used = sizeof frame - start;
        memmove(frame, frame + start, used);
        return false;
    }
    used = byte == Header ? 1 : 0;
    if (used) frame[0] = byte;
    return false;
}

bool TfLuna::update(const uint8_t* bytes, size_t count, uint32_t now) {
    bool changed = false;
    for (size_t i = 0; i < count; ++i) {
        if (receive(bytes[i], now)) changed = true;
    }
    if (last.connected && !last.present(now)) {
        last.connected = false;
        changed = true;
    }
    return changed;
}
