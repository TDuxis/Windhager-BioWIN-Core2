#include "../src/TfLuna.h"
#include <array>
#include <cassert>
#include <cstdio>

using Frame = std::array<uint8_t, 9>;

Frame frame(uint16_t cm, uint16_t strength, uint16_t temperatureRaw) {
    Frame out = {{0x59, 0x59, uint8_t(cm), uint8_t(cm >> 8), uint8_t(strength),
                  uint8_t(strength >> 8), uint8_t(temperatureRaw), uint8_t(temperatureRaw >> 8), 0}};
    for (size_t i = 0; i + 1 < out.size(); ++i) out.back() += out[i];
    return out;
}

int main() {
    TfLuna sensor;
    const auto& reading = sensor.reading();
    assert(reading.fresh(100) && !reading.present(100) && !reading.available(100));
    assert(!reading.fresh(5000) && !reading.present(5000));

    const auto partial = frame(28, 0x1234, 2250);
    const uint8_t noise[] = {0, 0x59, 1, 0x59};
    assert(!sensor.update(noise, sizeof noise, 100));
    assert(!sensor.update(partial.data(), 3, 100));
    assert(sensor.update(partial.data() + 3, partial.size() - 3, 200));
    assert(reading.available(200) && reading.updatedAt == 200);
    assert(reading.distanceCm == 28 && reading.heightCm() == 27 && reading.percent() == 49);
    assert(reading.strength == 0x1234 && reading.temperatureC == 25.25f);

    auto corrupt = frame(56, 12, 1800);
    ++corrupt.back();
    assert(!sensor.update(corrupt.data(), corrupt.size(), 5000));
    assert(reading.updatedAt == 200 && reading.distanceCm == 28);
    assert(reading.available(5199));
    assert(reading.present(5200) && !reading.fresh(5200) && !reading.available(5200));
    assert(sensor.update(nullptr, 0, 5201));
    assert(!reading.connected && !reading.present(5201));
    assert(reading.updatedAt == 200 && reading.strength == 0x1234 && reading.temperatureC == 25.25f);
    assert(!sensor.update(nullptr, 0, 5202));

    const auto almostFull = frame(6, 0, 1920);
    assert(sensor.update(almostFull.data(), almostFull.size(), UINT32_MAX - 100));
    assert(reading.available(100) && reading.distanceCm == 6);
    assert(reading.heightCm() == 49 && reading.percent() == 89);
    assert(reading.strength == 0 && reading.temperatureC == -16.0f);

    const auto empty = frame(55, 15, 2048);
    assert(sensor.update(empty.data(), empty.size(), 110));
    assert(reading.distanceCm == 55 && reading.heightCm() == 0 && reading.percent() == 0);
    const auto beyondEmpty = frame(400, 15, 2048);
    assert(sensor.update(beyondEmpty.data(), beyondEmpty.size(), 120));
    assert(reading.distanceCm == 400 && reading.heightCm() == 0 && reading.percent() == 0);
    const auto full = frame(0, 15, 2048);
    assert(sensor.update(full.data(), full.size(), 130));
    assert(reading.available(130) && reading.distanceCm == 0);
    assert(reading.heightCm() == 55 && reading.percent() == 100);
    puts("TF-Luna framing, checksum, REST freshness and the display scale passed");
}
