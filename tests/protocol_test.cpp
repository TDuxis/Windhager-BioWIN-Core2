#include "../src/Config.h"
#include "../src/Errors.h"
#include "../src/ActiveLon.h"
#include "../src/BioWinParameters.h"
#include "../src/HeatNexusPeer.h"
#include "../src/ScreenIdle.h"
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

Frame nv(uint16_t selector, std::initializer_list<uint8_t> data, bool transport = false,
         uint8_t source = 60) {
    Frame frame = {1, uint8_t(transport ? 0x05 : 0x35), 1, uint8_t(0x80 | source), 0, 0x54};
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
    const lon::NodeLink link{60, 127, 0x54, 1, 1};
    assert(lon::nvRequest(buffer, link, 0x73, 7, 13) == 10);
    const uint8_t fetch[] = {1, 0x19, 1, 0xff, 1, 0xbc, 0x54, 0x0d, 0x73, 7};
    assert(!memcmp(buffer, fetch, sizeof fetch));
    const uint8_t stamp[] = {7, 0xea, 12, 3, 19, 16, 30};
    assert(lon::clockUpdate(buffer, link, 0x100, stamp) == 16);
    const uint8_t clock[] = {1, 0x39, 1, 0xff, 1, 0xbc, 0x54, 0x81, 0, 7, 0xea, 12, 3, 19, 16, 30};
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

using ClockStage = biowin::ActiveLon::ClockStage;

struct ActiveTest {
    Listener listener{0x54, 1, 60, Profile::BioWin322};
    biowin::ActiveLon active{{60, 126, 0x54, 1, 1}};
    const biowin::ClockStamp time{{7, 0xea, 12, 3, 19, 16, 30}};

    Frame poll(uint32_t now, bool connected = true, bool ntp = true, bool fresh = true) {
        Frame sent;
        active.poll(now, connected, ntp ? &time : nullptr, listener, [fresh](Signal) { return fresh; },
                    [&](const uint8_t* d, size_t len) { sent.assign(d, d + len); return true; });
        return sent;
    }

    void receive(const Frame& frame, uint32_t now) {
        lon::Message message;
        assert(lon::parse(frame.data(), frame.size(), message));
        active.observe(message, now, &time);
    }

    void beginClockWrite() {
        active.queueClock();
        assert(poll(1000, true, false).empty());
        assert(active.clockStage() == ClockStage::Queued);
        assert(poll(1000) == Frame({1, 0x19, 1, 0xfe, 1, 0xbc, 0x54, 0, 0x73, 4}));
        // The returned timestamp can be uninitialised (all zeroes).
        receive(session(60, 126, 0x20, {0x33, 4, 0, 0, 0, 0, 0, 0, 0}), 1100);
        assert(active.clockStage() == ClockStage::CheckBinding);
        assert(poll(1999).empty());
        assert(poll(2000) == Frame({1, 0x19, 1, 0xfe, 1, 0xbc, 0x54, 1, 0x68, 2}));
    }
};

void testActiveReads() {
    ActiveTest test;
    assert(test.poll(1000, false, false, false).empty());
    assert(test.poll(1000).empty()); // Fresh passive readings need no request.
    assert(test.poll(1000, true, false, false) ==
           Frame({1, 0x19, 1, 0xfe, 1, 0xbc, 0x54, 0, 0x73, 0x24}));
    test.receive(session(60, 90, 0x20, {0x33, 0x24, 0x1c, 0x20}), 1050);
    test.receive(session(60, 126, 0x20, {0x33, 0x24, 0x1c, 0x20}), 1100);
    assert(test.poll(1999, true, false, false).empty());
    assert(test.poll(2000, true, false, false) ==
           Frame({1, 0x19, 1, 0xfe, 1, 0xbc, 0x54, 1, 0x73, 0x2a}));
}

void testClockSync() {
    ActiveTest test;
    test.beginClockWrite();
    test.receive(session(60, 90, 0x21, {0x28, 1, 0, 0x4f}), 2050);
    test.receive(session(60, 126, 0x20, {0x28, 1, 0, 0x4f}), 2060);
    assert(test.active.clockStage() == ClockStage::CheckBinding);
    test.receive(session(60, 126, 0x21, {0x28, 1, 0, 0x4f}), 2100);
    assert(test.poll(3000, true, false).empty());
    assert(test.poll(3000) == Frame({1, 0x39, 1, 0xfe, 1, 0xbc, 0x54, 0x81, 0,
                                    7, 0xea, 12, 3, 19, 16, 30}));
    assert(test.active.clockStage() == ClockStage::ReadBack && !test.active.clockOK());
    assert(test.poll(4000) == Frame({1, 0x19, 1, 0xfe, 1, 0xbc, 0x54, 2, 0x73, 4}));
    test.receive(session(60, 90, 0x22, {0x33, 4, 7, 0xea, 12, 3, 19, 16, 33}), 4050);
    assert(!test.active.clockOK());
    test.receive(session(60, 126, 0x22, {0x33, 4, 7, 0xea, 12, 3, 19, 16, 33}), 4100);
    assert(test.active.clockStage() == ClockStage::Verified && test.poll(5000).empty());

    ActiveTest correct;
    correct.active.queueClock();
    assert(!correct.poll(1000).empty());
    correct.receive(session(60, 126, 0x20, {0x33, 4, 7, 0xea, 12, 3, 19, 16, 30}), 1100);
    assert(correct.active.clockStage() == ClockStage::Current && correct.poll(2000).empty());

    ActiveTest invalid;
    invalid.beginClockWrite();
    invalid.receive(session(60, 126, 0x21, {0x28, 0x41, 0, 0x4f}), 2100);
    assert(invalid.active.clockStage() == ClockStage::InvalidBinding && invalid.poll(3000).empty());

    ActiveTest stale;
    stale.beginClockWrite();
    stale.receive(session(60, 126, 0x21, {0x28, 1, 0, 0x4f}), 2800);
    assert(stale.poll(3000).empty() && stale.active.clockStage() == ClockStage::InvalidBinding);

    ActiveTest wrong;
    wrong.beginClockWrite();
    wrong.receive(session(60, 126, 0x21, {0x28, 1, 0, 0x4f}), 2100);
    assert(!wrong.poll(3000).empty() && !wrong.poll(4000).empty());
    wrong.receive(session(60, 126, 0x22, {0x33, 4, 7, 0xea, 12, 3, 18, 16, 30}), 4100);
    assert(wrong.active.clockStage() == ClockStage::Unverified);

    const biowin::ClockStamp midnight{{7, 0xeb, 1, 1, 0, 0, 0}};
    const uint8_t beforeMidnight[] = {7, 0xea, 12, 31, 23, 59, 57};
    assert(biowin::clockAgrees(beforeMidnight, sizeof beforeMidnight, midnight));
}

void testParametersAndStatus() {
    biowin::Parameters parameters;
    assert(parameters.nextRead(0, 0) == 0);
    assert(parameters.nextRead(0x0c, 0) == 0x0d);
    assert(parameters.nextRead(0x34, 0) == 0);
    lon::Message message;
    Frame frame = session(60, 90, 0x23, {0x33, 0, 0x12, 0x34});
    assert(lon::parse(frame.data(), frame.size(), message));
    parameters.observe(message, 1000);
    assert(parameters.values[0].fresh(1500));
    assert(parameters.nextRead(0, 1500) == 1);
    assert(parameters.nextRead(0, 181000) == 0);
    char text[64];
    biowin::formatParameter(text, sizeof text, biowin::NvType::Raw, parameters.values[0]);
    assert(!strcmp(text, "1234"));
    assert(!strcmp(biowin::burnerState(0x0100), "Standby") && !biowin::burnerState(0x0199));
    biowin::ParameterValue state;
    state.length = 2;
    state.data[0] = 1;
    biowin::formatParameter(text, sizeof text, biowin::NvType::BurnerState, state);
    assert(!strcmp(text, "Standby"));
    state.data[1] = 0xff;
    biowin::formatParameter(text, sizeof text, biowin::NvType::BurnerState, state);
    assert(!strcmp(text, "01FF"));
    state.data[0] = 3;
    state.data[1] = 1;
    biowin::formatParameter(text, sizeof text, biowin::NvType::BurnerState, state);
    assert(!strcmp(text, "Tändning"));
    state.data[0] = 5;
    biowin::formatParameter(text, sizeof text, biowin::NvType::BurnerState, state);
    assert(!strcmp(text, "Full effekt"));
    state.data[1] = 2;
    biowin::formatParameter(text, sizeof text, biowin::NvType::BurnerState, state);
    assert(!strcmp(text, "Modulering"));
    state.data[1] = 3;
    biowin::formatParameter(text, sizeof text, biowin::NvType::BurnerState, state);
    assert(!strcmp(text, "Effektdrift (0503)"));
    assert(!strcmp(biowin::burnerState(0x0601), "Eftergång"));
    state.data[0] = 8;
    state.data[1] = 0;
    biowin::formatParameter(text, sizeof text, biowin::NvType::BurnerState, state);
    assert(!strcmp(text, "Self-test"));
    const auto* alarm = errorInfo(133);
    assert(alarm && !strcmp(alarm->text, "Överhettningsskydd utlöst"));

    Listener listener(0x54, 1, 60, Profile::BioWin322);
    biowin::ActiveLon scheduler({60, 126, 0x54, 1, 1});
    uint8_t index = 0xff;
    const auto fresh = [](Signal signal) { return signal != Signal::Clock; };
    const auto send = [&](const uint8_t* d, size_t n) {
        assert(n == 10 && d[8] == 0x73);
        index = d[9];
        return true;
    };
    const auto extra = [](unsigned next) { return int(next); };
    scheduler.poll(1000, true, nullptr, listener, fresh, send, extra);
    assert(index == 0x04); // A permanently missing clock reading leaves every other slot available.
    scheduler.poll(2000, true, nullptr, listener, fresh, send, extra);
    assert(index == 0);
    scheduler.poll(3000, true, nullptr, listener, fresh, send, extra);
    assert(index == 0x04);
    scheduler.poll(4000, true, nullptr, listener, fresh, send, extra);
    assert(index == 1);
}

void testScreenIdle() {
    ScreenIdle screen;
    using Event = ScreenIdle::Event;
    screen.start(UINT32_MAX - 1000);
    assert(screen.update(UINT32_MAX - 500, true) == Event::Pressed);
    assert(screen.update(59498, false) == Event::None && !screen.sleeping());
    assert(screen.update(59499, false) == Event::Sleep && screen.sleeping());
    assert(screen.update(60000, false) == Event::None);
    assert(screen.update(61000, true) == Event::Wake && !screen.sleeping());
    assert(screen.update(61001, false) == Event::None);
    assert(screen.update(62000, true) == Event::Pressed);
    assert(screen.update(122000, false) == Event::Sleep);
}

void testDiscovery() {
    const lon::NodeLink link{60, 126, 0x54, 1, 1};
    lon::Discovery discovery(link);
    lon::Message msg;
    const auto observe = [&](const Frame& frame, uint32_t now) {
        size_t payload;
        if (!lon::valid(frame.data(), frame.size()) ||
            !lon::readHeader(frame.data(), frame.size() - 2, msg, payload)) return false;
        discovery.track(msg, now);
        if (!lon::parse(frame.data(), frame.size(), msg)) return false;
        discovery.observe(msg, now);
        return true;
    };
    auto traffic = session(10, 60, 0, {0x40, 0});
    traffic.back() ^= 1;
    assert(!observe(traffic, 1000) && !discovery.node(10).frames);
    assert(observe(session(10, 60, 0, {0x40, 0}, 2), 1000) && !discovery.node(10).frames);
    assert(observe(session(10, 60, 0, {0x40, 0}), 1000) && discovery.node(10).frames == 1);
    assert(!discovery.next(1000).node && !discovery.scanComplete());
    discovery.startScan();

    uint8_t bytes[16];
    auto probe = discovery.next(1000);
    assert(probe.type == lon::Probe::Type::Identify && probe.node == 10);
    assert(probe.build(bytes, link, 3) == 10);
    assert(bytes[5] == 0x8a && bytes[7] == 3 && bytes[8] == 0x61 && bytes[9] == 1);
    discovery.sent(probe, 1000);
    assert(observe(session(10, 126, 0x23, {0x21, 1, 2, 3, 4, 5, 6, 0x90, 1, 0, 0x10,
                                          1, 0x0a, 5, 0x88}), 1100));
    assert(msg.neuronId && msg.neuronId[5] == 6 && msg.len == 8);
    const auto* profile = lon::moduleProfile(discovery.node(10).program);
    assert(profile && profile->function == 14 && profile->indices[1] == 35);

    probe = discovery.next(1200);
    assert(probe.type == lon::Probe::Type::Status && probe.node == 1);
    assert(probe.build(bytes, link, 4) == 9 && bytes[5] == 0x81 && bytes[8] == 0x51);
    discovery.sent(probe, 1200);
    assert(observe(session(1, 126, 0x24, {0x31, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 3, 0, 1}), 1250));
    assert(probe.answeredBy(msg) && discovery.node(1).statusReply);
    probe = discovery.next(1300);
    assert(probe.node == 1 && probe.type == lon::Probe::Type::Identify);
    discovery.sent(probe, 1300);
    const auto read = discovery.next(1400);
    assert(read.node == 10 && read.type == lon::Probe::Type::Fetch);
    assert(observe(session(10, 126, 0x25, {0x33, 35, 0x11, 0x94}), 1500));
    assert(discovery.node(10).values[1].value == 45 && discovery.node(10).values[1].fresh(1500));
    assert(!discovery.node(10).values[1].fresh(121500));
    assert(observe(session(10, 126, 0x25, {0x33, 36, 200}), 1500));
    assert(discovery.node(10).values[3].value == 1);
    assert(observe(session(10, 126, 0x25, {0x33, 35, 0x7f, 0xff}), 1600));
    assert(std::isnan(discovery.node(10).values[1].value));

    Listener listener(0x54, 1, 60, Profile::BioWin322);
    biowin::ActiveLon scheduler(link);
    lon::Discovery sweep(link);
    const auto fresh = [](Signal) { return true; };
    Frame out;
    const auto send = [&](const uint8_t* d, size_t size) {
        out.assign(d, d + size);
        return true;
    };
    const auto extra = [](unsigned) { return -1; };
    scheduler.poll(2498, true, nullptr, listener, fresh, send, extra, &sweep);
    assert(out.empty() && sweep.scannedThrough() == 0);
    sweep.startScan();
    scheduler.poll(2499, true, nullptr, listener, fresh, send, extra, &sweep);
    assert(out.empty());
    scheduler.poll(2500, true, nullptr, listener, fresh, send, extra, &sweep);
    assert(out.size() == 9 && out[5] == 0x81 && out[8] == 0x51);
    out.clear();
    scheduler.poll(4999, true, nullptr, listener, fresh, send, extra, &sweep);
    assert(out.empty());
    scheduler.poll(5000, true, nullptr, listener, fresh, send, extra, &sweep);
    assert(out.size() == 9 && out[5] == 0x82 && out[8] == 0x51);

    unsigned probes = 2;
    for (uint32_t now = 7500; !sweep.scanComplete(); now += 2500) {
        const auto next = sweep.next(now);
        if (!next.node) break;
        assert(next.type == lon::Probe::Type::Status && next.node != 60 && next.node != 126);
        assert(++probes <= lon::lastNode - 2);
        sweep.sent(next, now);
    }
    assert(sweep.scanComplete() && sweep.scannedThrough() == lon::lastNode);
    assert(probes == lon::lastNode - 2 && !sweep.next(1200000).node);
    sweep.startScan();
    assert(!sweep.scanComplete() && sweep.scannedThrough() == 0 && sweep.next(1200100).node == 1);
}

void testHeatNexusPeerPaths() {
    heatnexus::PeerPath route;
    using Kind = heatnexus::PeerPath::Kind;
    assert(heatnexus::parsePeerPath("/api/1.0/lookup/1/10/32", route));
    assert(route.node == 10 && route.function == 32 && route.kind == Kind::Menus);
    assert(heatnexus::parsePeerPath("/api/1.0/lookup/1/10/32/0", route) && route.kind == Kind::Menu);
    assert(heatnexus::parsePeerPath("/api/1.0/datapoint/1/10/0/1/21/0", route));
    assert(route.kind == Kind::Value && route.group == 1 && route.member == 21);
    assert(!heatnexus::parsePeerPath("/api/1.0/lookup/1/0/32", route));
    assert(!heatnexus::parsePeerPath("/api/1.0/lookup/1/128/32", route));
    assert(!heatnexus::parsePeerPath("/api/1.0/lookup/1/10/0/1/21/0/0", route));
    assert(!heatnexus::parsePeerPath("/api/1.0/datapoint/1/10/32", route));
}

void testInstalledModules() {
    lon::Discovery discovery({60, 126, 0x54, 1, 1});
    for (const auto& module : LON_MODULES) discovery.bindModule(module);
    assert(!strcmp(discovery.node(2).name(), "WVF") && !discovery.node(2).profile());
    assert(!strcmp(discovery.node(90).name(), "InfoWIN") && !discovery.node(90).profile());
    const auto& uml = discovery.node(10);
    assert(!uml.program && uml.profile() && uml.profile()->indices[4] == 37);
    assert(!uml.frames && !discovery.next(1000).node && !discovery.next(1000, true).node);

    const auto receive = [&](const Frame& frame, uint32_t now) {
        lon::Message message;
        assert(lon::parse(frame.data(), frame.size(), message));
        discovery.track(message, now);
        discovery.observe(message, now);
    };
    receive(nv(0x00, {0xfd, 0xd7}, false, 10), 1000);
    receive(nv(0x10, {0x13, 0x88}, true, 10), 1100);
    assert(uml.frames == 2 && uml.values[0].fresh(1100) && uml.values[2].fresh(1100));
    assert(uml.values[0].value == -5.53f && uml.values[2].value == 50);
    const auto probe = discovery.next(1100, true);
    assert(probe.type == lon::Probe::Type::Fetch && probe.node == 10 && probe.index == 35);
    assert(!discovery.next(1100).node && discovery.scannedThrough() == 0);
    receive(nv(0x10, {0x07, 0xd0}, false, 2), 1200);
    assert(uml.values[2].value == 50);

    receive(session(10, 126, 0x21, {0x33, 35, 0x10, 0x68}), 1800);
    receive(session(10, 126, 0x22, {0x33, 36, 200}), 1900);
    receive(session(10, 126, 0x23, {0x33, 37, 0xec, 0x78}), 2000);
    assert(uml.values[1].value == 42 && uml.values[3].value == 1 && uml.values[4].value == -25);

    receive(session(10, 126, 0x24, {0x21, 1, 2, 3, 4, 5, 6, 0x9f, 0xff, 0xff,
                                   0xaa, 0x55, 3, 5, 0x22}), 2100);
    assert(!strcmp(uml.name(), "InfoWIN") && uml.profile()->function == -1);
    assert(!uml.values[0].fresh(2100) && !uml.values[4].fresh(2100));
    receive(nv(0x10, {0x13, 0x88}, true, 10), 2200);
    assert(!uml.values[2].fresh(2200));
}

int main() {
    testExistingProtocol();
    testTrafficWithoutRequests();
    testIndexedAndLearnedValues();
    testConfiguredBioWinBeforeDeviceId();
    testConfigCorrelation();
    testMalformedAndUnrelatedTraffic();
    testActiveReads();
    testClockSync();
    testParametersAndStatus();
    testScreenIdle();
    testDiscovery();
    testHeatNexusPeerPaths();
    testInstalledModules();
    std::puts("LON, clock, burner status, parameter scanning and display timeout tests passed");
}
