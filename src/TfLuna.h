#pragma once
#include <stddef.h>
#include <stdint.h>

struct TfLunaReading {
    static constexpr uint32_t TimeoutMs = 5000;
    static constexpr unsigned EmptyDistanceCm = 56;

    uint32_t updatedAt = 0;
    uint16_t distanceCm = 0;
    uint16_t strength = 0;
    float temperatureC = 0;
    bool connected = false;

    bool fresh(uint32_t now) const { return now - updatedAt < TimeoutMs; }
    bool present(uint32_t now) const { return connected && now - updatedAt <= TimeoutMs; }
    bool available(uint32_t now) const { return connected && fresh(now); }
    unsigned percent() const {
        if (distanceCm >= EmptyDistanceCm) return 0;
        const unsigned filledCm = EmptyDistanceCm - distanceCm;
        return (100u * filledCm + EmptyDistanceCm / 2) / EmptyDistanceCm;
    }
};

class TfLuna {
    uint8_t frame[9]{};
    size_t used = 0;
    TfLunaReading last;

    bool receive(uint8_t byte, uint32_t now);

public:
    bool update(const uint8_t* bytes, size_t count, uint32_t now);
    const TfLunaReading& reading() const { return last; }
};
