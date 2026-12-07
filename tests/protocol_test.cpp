#include "../src/Config.h"
#include "../src/Errors.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <vector>

using biowin::Listener;
using biowin::Profile;
using biowin::Reading;
using biowin::Signal;
using Frame = std::vector<uint8_t>;

Frame withCrc(Frame frame) {
    const uint16_t crc = lon::crc(frame.data(), frame.size());
    frame.push_back(crc >> 8);
    frame.push_back(crc & 0xff);
    return frame;
}

Frame session(uint8_t source, uint8_t destination, uint8_t service,
              std::initializer_list<uint8_t> apdu, uint8_t subnet = 1,
              uint8_t domain = 0x54, bool priority = false) {
    Frame frame = {uint8_t(priority ? 0x81 : 1), 0x19, subnet, uint8_t(0x80 | source),
                   1, uint8_t(0x80 | destination), domain, service};
    frame.insert(frame.end(), apdu);
    return withCrc(frame);
}

Frame nv(uint16_t selector, std::initializer_list<uint8_t> data, bool transport = false) {
    Frame frame = {1, uint8_t(transport ? 0x05 : 0x35), 1, 0xbc, 0, 0x54};
    if (transport) frame.push_back(0x11); // Unacknowledged, repeated TPDU.
    frame.push_back(0x80 | (selector >> 8));
    frame.push_back(selector & 0xff);
    frame.insert(frame.end(), data);
    return withCrc(frame);
}

struct Receiver {
    Listener listener;
    Frame frame;
    Reading reading;

    explicit Receiver(Profile profile = Profile::Auto) : listener(0x54, 1, 60, profile) {}

    bool receive(const Frame& bytes, uint32_t now = 0) {
        frame = bytes;
        lon::Message message;
        return lon::parse(frame.data(), frame.size(), message) && listener.observe(message, now, reading);
    }

    void expect(const Frame& bytes, Signal signal, float value) {
        assert(receive(bytes));
        assert(reading.signal == signal && std::fabs(reading.value - value) < 0.001f);
    }

    void binding(uint8_t index, uint16_t config) {
        assert(!receive(session(90, 60, 3, {0x68, index})));
        assert(!receive(session(60, 90, 0x23, {0x28, uint8_t(config >> 8), uint8_t(config), 0})));
    }
};

void testExistingProtocol() {
    assert(lon::crc(reinterpret_cast<const uint8_t*>("123456789"), 9) == 0xd64e);
    uint8_t buffer[32];
    assert(lon::fetch(buffer, 60, 127, 0x54, 7, 13) == 10);
    const uint8_t fetch[] = {1, 0x19, 1, 0xff, 1, 0xbc, 0x54, 0x0d, 0x73, 7};
    assert(!memcmp(buffer, fetch, sizeof fetch));
    assert(lon::clock(buffer, 126, 0x54, 2, 2026, 12, 3, 19, 16, 30) == 15);
    const uint8_t clock[] = {1, 0x35, 1, 0xfe, 2, 0x54, 0x81, 0, 7, 0xea, 12, 3, 19, 16, 30};
    assert(!memcmp(buffer, clock, sizeof clock));
    assert(errorInfo(171) && !errorInfo(65534));
    for (const auto& a : errors) {
        for (const auto& b : errors) {
            if (&a != &b) assert(a.code != b.code);
        }
    }
}

void testTrafficWithoutRequests() {
    Receiver receiver;
    receiver.expect(nv(0x110, {0x1c, 0x20}), Signal::Water, 72);
    receiver.expect(nv(0x101, {0, 171}, true), Signal::Fault, 171);
    receiver.expect(nv(0x101, {0xff, 0xff}), Signal::Fault, 0);
    receiver.expect(session(60, 90, 0x23, {0x81, 0x10, 0x1c, 0x20}), Signal::Water, 72);
    receiver.expect(session(60, 90, 0x23, {0xc1, 0x10, 0x1c, 0x20}), Signal::Water, 72);
    // CRC and frame bytes from the BioWIN owner's capture (#6947062).
    receiver.expect({0, 0x19, 1, 0xbc, 1, 0xda, 0x54, 0x22, 0x0b, 1, 0x0a, 0xc8, 0x94, 0x48},
                    Signal::Power, 100);
    receiver.expect(session(60, 90, 0x23, {0x0b, 1, 9, 0x0e, 0x3f}), Signal::Flue, 91.55f);
    receiver.expect(session(60, 126, 0x2d, {0x0b, 1, 0x0a, 80}), Signal::Power, 40);
    assert(!receiver.receive(session(60, 90, 0x23, {0x0b, 2, 0x0a, 80})));
    assert(!receiver.receive(session(60, 90, 0x23, {0x0b, 1, 0x0a, 201})));
    assert(!receiver.receive(session(60, 90, 0x23, {0x0b, 1, 0x0b, 80})));
    assert(!receiver.receive(session(60, 90, 0x23, {0x0b, 1, 0x0a, 0, 80})));
    assert(!receiver.receive(session(60, 90, 0x23, {0x33, 0x17, 80})));
    assert(!receiver.receive(nv(0x17, {80}))); // An index is insufficient selector evidence.
    assert(!receiver.receive(nv(0x110, {0x7f, 0xff})));
    assert(!receiver.receive(nv(0x100, {7, 0xea, 12, 3, 19, 16, 30})));
}

void testIndexedAndLearnedValues() {
    Receiver receiver;
    assert(!receiver.receive(session(60, 90, 0x23, {0x21, 1, 2, 3, 4, 5, 6,
                                                    0x90, 1, 0, 0x14, 3, 0x0a, 5, 0x51})));
    receiver.expect(session(60, 90, 0x23, {0x33, 0x24, 0x1c, 0x20}), Signal::Water, 72);
    receiver.expect(session(60, 90, 0x23, {0x33, 0x2a, 0x0e, 0x3f}), Signal::Flue, 91.55f);
    receiver.expect(session(60, 90, 0x23, {0x33, 0x17, 80}), Signal::Power, 40);
    receiver.expect(session(60, 126, 0x26, {0x33, 0x14, 0, 42}), Signal::Feed, 4.2f);
    receiver.expect(session(60, 90, 0x23, {0x33, 0x05, 0, 171}), Signal::Fault, 171);
    assert(receiver.receive(session(60, 90, 0x23, {0x33, 0x1a, 1, 2, 3, 4})));
    assert(receiver.reading.signal == Signal::State && !receiver.reading.displayState);
    assert(receiver.reading.len == 4 && receiver.reading.data[3] == 4);
    assert(receiver.receive(session(60, 90, 0x23, {0x33, 4, 7, 0xe8, 2, 29, 19, 16, 30})));
    assert(receiver.reading.signal == Signal::Clock && lon::be(receiver.reading.data) == 2024);
    assert(!receiver.receive(session(60, 90, 0x23, {0x33, 4, 7, 0xea, 2, 29, 19, 16, 30})));
    assert(!receiver.receive(session(60, 90, 0x23, {0x33, 0x14, 0xff, 0xff})));
    assert(!receiver.receive(session(60, 90, 0x23, {0x33, 0x25, 80})));

    receiver.binding(0x17, 0x4211);
    receiver.binding(0x2a, 0x4212);
    receiver.binding(0x1a, 0x4213);
    receiver.binding(0x04, 0x4214);
    receiver.binding(0x14, 0x0215);
    receiver.expect(nv(0x211, {80}), Signal::Power, 40);
    receiver.expect(nv(0x212, {0x0e, 0x3f}), Signal::Flue, 91.55f);
    assert(receiver.receive(nv(0x213, {1, 2, 3, 4})) && receiver.reading.signal == Signal::State);
    assert(receiver.receive(nv(0x214, {7, 0xe8, 2, 29, 19, 16, 30})));
    assert(receiver.reading.signal == Signal::Clock);
    receiver.expect(withCrc({1, 0x39, 1, 0xda, 1, 0xbc, 0x54, 0x82, 0x15, 0, 42}),
                    Signal::Feed, 4.2f);
    assert(!receiver.receive(nv(0x215, {0, 42}))); // Input, not a boiler output.
    receiver.binding(0x17, 0x4216);
    assert(!receiver.receive(nv(0x211, {80})));
    receiver.expect(nv(0x216, {80}), Signal::Power, 40);
    receiver.binding(0x2a, 0x4216);
    assert(!receiver.receive(nv(0x216, {80}))); // Ambiguous selector.

    Receiver pmx(Profile::PMX270);
    pmx.expect(session(60, 90, 0x23, {0x33, 0x0f, 0x1c, 0x20}), Signal::Water, 72);
    assert(pmx.receive(session(60, 90, 0x23, {0x33, 0x10, '4', '0', 0, 1})));
    assert(pmx.reading.signal == Signal::State && pmx.reading.displayState);
    assert(!pmx.receive(session(60, 90, 0x23, {0x33, 0x31, 0x0e, 0x3f})));
    pmx.expect(session(60, 90, 0x23, {0x33, 0x38, 0x0e, 0x3f}), Signal::Flue, 91.55f);
}

void testConfiguredBioWinBeforeDeviceId() {
    Receiver receiver(BOILER_PROFILE);
    receiver.expect(session(60, 90, 0x23, {0x33, 0x17, 80}), Signal::Power, 40);
    receiver.expect(session(60, 90, 0x23, {0x0b, 1, 0x0a, 80}), Signal::Power, 40);
    receiver.expect(session(60, 90, 0x23, {0x33, 0x2a, 0x0e, 0x3f}), Signal::Flue, 91.55f);
    receiver.expect(session(60, 90, 0x23, {0x0b, 1, 9, 0x0e, 0x3f}), Signal::Flue, 91.55f);
}

void testConfigCorrelation() {
    Receiver receiver(Profile::BioWin322);
    assert(!receiver.receive(session(60, 90, 0x23, {0x28, 0x42, 0x11, 0})));
    assert(!receiver.receive(nv(0x211, {80})));
    assert(!receiver.receive(session(90, 60, 3, {0x68, 0x17}, 2, 0x54, true), 10));
    assert(!receiver.receive(session(91, 60, 3, {0x68, 0x2a}), 11));
    assert(!receiver.receive(session(60, 90, 0x23, {0x28, 0x42, 0x11, 0}), 12));
    assert(!receiver.receive(withCrc({0x81, 0x19, 1, 0xbc, 2, 0xda, 0x55, 0x23,
                                     0x28, 0x42, 0x11, 0}), 12));
    assert(!receiver.receive(nv(0x211, {80})));
    assert(!receiver.receive(session(60, 91, 0x23, {0x28, 0x42, 0x12, 0}), 13));
    assert(!receiver.receive(withCrc({0x81, 0x19, 1, 0xbc, 2, 0xda, 0x54, 0x23,
                                     0x28, 0x42, 0x11, 0}), 14));
    receiver.expect(nv(0x211, {80}), Signal::Power, 40);
    receiver.expect(nv(0x212, {0x0e, 0x3f}), Signal::Flue, 91.55f);
    assert(!receiver.receive(session(90, 60, 3, {0x68, 0x17}), 20));
    assert(!receiver.receive(session(60, 90, 0x23, {0x28, 0x42, 0x13, 0}), 3020));
    assert(!receiver.receive(nv(0x213, {80})));
    assert(!receiver.receive(session(90, 60, 3, {0x68, 0x17}), 3030));
    assert(!receiver.receive(session(90, 60, 3, {0x73, 0x17}), 3031));
    assert(!receiver.receive(session(60, 90, 0x23, {0x28, 0x42, 0x13, 0}), 3032));
    assert(!receiver.receive(nv(0x213, {80})));

    Receiver unknown;
    unknown.binding(0x0d, 0x4110);
    unknown.expect(session(60, 90, 0x23, {0x33, 0x0d, 0x1c, 0x20}), Signal::Water, 72);
}

void testMalformedAndUnrelatedTraffic() {
    Receiver receiver(Profile::BioWin322);
    auto corrupt = nv(0x110, {0x1c, 0x20});
    corrupt[8] ^= 1;
    assert(!receiver.receive(corrupt));
    assert(!receiver.receive(session(59, 90, 0x23, {0x33, 0x17, 80})));
    assert(!receiver.receive(session(60, 90, 0x23, {0x33, 0x17, 80}, 2)));
    assert(!receiver.receive(session(60, 90, 0x23, {0x33, 0x17, 80}, 1, 0x55)));
    assert(!receiver.receive(session(60, 90, 0x23, {0x33, 0xff, 0})));
    assert(!receiver.receive(session(60, 90, 0x23, {0x81, 0x10})));
    assert(!receiver.receive(session(60, 90, 3, {0x81, 0x10, 0x1c, 0x20})));
    assert(!receiver.receive(nv(0x110, {0x1c})));
    assert(!receiver.receive(withCrc({1, 0x45, 1, 0xbc, 0, 0x54, 0x5f, 8, 0x81, 0x10})));
    assert(!receiver.receive(withCrc({1, 0x05, 1, 0xbc, 0, 0x54, 0x5f, 8, 0x81, 0x10})));
}

int main() {
    static_assert(!ENABLE_TX && !AUTO_CLOCK, "Default firmware must listen without transmitting");
    testExistingProtocol();
    testTrafficWithoutRequests();
    testIndexedAndLearnedValues();
    testConfiguredBioWinBeforeDeviceId();
    testConfigCorrelation();
    testMalformedAndUnrelatedTraffic();
    std::puts("LON protocol and passive BioWIN decoding tests passed");
}
