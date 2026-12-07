#pragma once
#include "Protocol.h"

namespace biowin {
enum class Profile : uint8_t { Auto, BioWin322, BioWin360, BioWin453, BioWin624, BioWin660, PMX270 };
enum class Signal : uint8_t { Water, Flue, Power, Feed, Fault, State, Clock, Count };

// LonScan v0.4.2 (Windhager XIFs), in Signal order. BioWin 4.54 shares the 4.53 map.
constexpr uint8_t indices[][unsigned(Signal::Count)] = {
    {},
    {0x24, 0x2a, 0x17, 0x14, 0x05, 0x1a, 0x04}, // 3.22
    {0x24, 0x27, 0x17, 0x13, 0x05, 0x1a, 0x04}, // 3.60
    {0x24, 0x2a, 0x18, 0x14, 0x05, 0x1b, 0x04}, // 4.53/4.54
    {0x26, 0x2b, 0x18, 0x14, 0x05, 0x1b, 0x04}, // 6.24
    {0x26, 0x2a, 0x18, 0x14, 0x05, 0x1b, 0x04}, // 6.60
    {0x34, 0x38, 0x25, 0x1b, 0x07, 0x10, 0x04}, // PMX 2.70
};

inline Profile identify(const uint8_t* id) {
    const uint8_t prefix[] = {0x90, 1, 0, 0x14};
    if (memcmp(id, prefix, sizeof prefix) || id[5] != 0x0a || id[6] != 5) return Profile::Auto;
    if (id[4] == 1 && id[7] == 7) return Profile::PMX270;
    if (id[4] != 3) return Profile::Auto;
    switch (id[7]) {
        case 0x51: return Profile::BioWin322;
        case 0x61: return Profile::BioWin360;
        case 0x27: case 0x28: return Profile::BioWin453;
        case 0x35: return Profile::BioWin624;
        case 0x38: return Profile::BioWin660;
        default: return Profile::Auto;
    }
}

struct Reading {
    Signal signal = Signal::Count;
    float value = 0;
    // Text/structure payloads reference the current frame and are consumed synchronously.
    const uint8_t* data = nullptr;
    size_t len = 0;
    bool displayState = false;
};

inline bool validClock(const uint8_t* data, size_t len) {
    if (len != 7) return false;
    const unsigned year = lon::be(data), month = data[2], day = data[3];
    if (year < 2020 || year > 2100 || month < 1 || month > 12 || !day ||
        data[4] > 23 || data[5] > 59 || data[6] > 59) return false;
    const uint8_t days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    return day <= unsigned(days[month - 1]) + (month == 2 && leap);
}

inline bool decode(Signal signal, bool displayState, const uint8_t* data, size_t len,
                   Reading& reading) {
    Reading result;
    result.signal = signal;
    switch (signal) {
        case Signal::Water:
            if (len != 2 || lon::be(data) == 0x7fff) return false;
            result.value = int16_t(lon::be(data)) / 100.f;
            break;
        case Signal::Flue:
            if (len != 2 || lon::be(data) == 0x7fff || lon::be(data) == 0xffff) return false;
            result.value = lon::be(data) / 10.f - 273.15f;
            break;
        case Signal::Power:
            if (len != 1 || data[0] > 200) return false;
            result.value = data[0] / 2.f;
            break;
        case Signal::Feed:
            if (len != 2 || lon::be(data) == 0xffff) return false;
            result.value = lon::be(data) / 10.f;
            break;
        case Signal::Fault:
            if (len != 2) return false;
            result.value = lon::be(data) == 0xffff ? 0 : lon::be(data);
            break;
        case Signal::State:
            if (!len || (displayState && len < 4)) return false;
            result.displayState = displayState;
            result.data = data;
            result.len = len;
            break;
        case Signal::Clock:
            if (!validClock(data, len)) return false;
            result.data = data;
            result.len = len;
            break;
        default: return false;
    }
    reading = result;
    return true;
}

class Listener {
    static constexpr uint32_t requestLifetime = 3000;
    static constexpr uint16_t knownConfig = 0x8000, output = 0x4000;
    struct Request {
        bool used = false, priority = false;
        uint8_t subnet = 0, node = 0, transaction = 0;
        uint16_t index = 0;
        uint32_t observed = 0;
    };
    Request requests[16];
    uint16_t configurations[64] = {};
    const uint8_t domain, subnet, node;
    const Profile configuredProfile;
    Profile profile;

    static Signal knownSelectorSignal(uint16_t selector) {
        // Independently observed Windhager broadcasts (MESWiFi / LonDissector).
        if (selector == 0x110) return Signal::Water;
        if (selector == 0x101) return Signal::Fault;
        return Signal::Count;
    }

    Signal indexSignal(uint16_t index) const {
        // PMX also exposes WET_nvoTist, the source of its observed 0x110 broadcast.
        if (profile == Profile::PMX270 && index == 0x0f) return Signal::Water;
        if (profile != Profile::Auto) {
            for (unsigned s = 0; s < unsigned(Signal::Count); ++s) {
                if (indices[unsigned(profile)][s] == index) return Signal(s);
            }
        }
        if (index < sizeof configurations / sizeof *configurations) {
            const uint16_t config = configurations[index];
            if ((config & (knownConfig | output)) == (knownConfig | output)) {
                return knownSelectorSignal(config & 0x3fff);
            }
        }
        return Signal::Count;
    }

    Signal selectorSignal(uint16_t selector) const {
        int match = -1;
        for (unsigned i = 0; i < sizeof configurations / sizeof *configurations; ++i) {
            if (configurations[i] != (knownConfig | output | selector)) continue;
            if (match >= 0) return Signal::Count;
            match = i;
        }
        if (match >= 0) return indexSignal(match);
        return knownSelectorSignal(selector);
    }

    void observeRequest(const lon::Message& message, uint32_t now) {
        Request* slot = nullptr;
        Request* oldest = &requests[0];
        for (auto& request : requests) {
            if (request.used && request.subnet == message.sourceSubnet && request.node == message.source &&
                request.transaction == message.transaction && request.priority == message.priority) {
                request.used = false;
                slot = &request;
                break;
            }
            if (!request.used || now - request.observed >= requestLifetime) slot = &request;
            if (now - request.observed > now - oldest->observed) oldest = &request;
        }
        if (message.kind != lon::Kind::ConfigRequest ||
            message.key >= sizeof configurations / sizeof *configurations) return;
        if (!slot) slot = oldest;
        *slot = Request{};
        slot->used = true;
        slot->priority = message.priority;
        slot->subnet = message.sourceSubnet;
        slot->node = message.source;
        slot->transaction = message.transaction;
        slot->index = message.key;
        slot->observed = now;
    }

    void observeConfig(const lon::Message& message, uint32_t now) {
        for (auto& request : requests) {
            if (!request.used || request.subnet != message.destinationSubnet ||
                request.node != message.destination || request.transaction != message.transaction ||
                request.priority != message.priority) continue;
            request.used = false;
            if (now - request.observed < requestLifetime) {
                configurations[request.index] = knownConfig | (lon::be(message.data) & 0x7fff);
            }
            return;
        }
    }

public:
    Listener(uint8_t domain, uint8_t subnet, uint8_t node, Profile configuredProfile)
        : domain(domain), subnet(subnet), node(node), configuredProfile(configuredProfile),
          profile(configuredProfile) {}

    uint8_t pollIndex(Signal signal) const { return indices[unsigned(profile)][unsigned(signal)]; }

    bool observe(const lon::Message& message, uint32_t now, Reading& reading) {
        if (message.domain != domain) return false;
        const bool fromBoiler = message.sourceSubnet == subnet && message.source == node;
        const bool toBoiler = message.unicast && message.destinationSubnet == subnet &&
                              message.destination == node;
        const uint16_t key = message.key;
        Signal signal = Signal::Count;
        if (!fromBoiler) {
            if (!toBoiler) return false;
            if (message.kind == lon::Kind::ConfigRequest || message.kind == lon::Kind::OtherRequest) {
                observeRequest(message, now);
            }
            // A learned input can be interpreted when the frame addresses this exact boiler.
            if (message.kind == lon::Kind::NvUpdate && key < 0x1fff && profile != Profile::Auto &&
                configurations[pollIndex(Signal::Feed)] == (knownConfig | key)) signal = Signal::Feed;
        } else {
            switch (message.kind) {
                case lon::Kind::FetchReply: signal = indexSignal(key); break;
                case lon::Kind::DapReply:
                    // Reported BioWIN InfoWIN reads (application code 0x0b).
                    if (profile != Profile::PMX270 && key == 0x09) signal = Signal::Flue;
                    if (profile != Profile::PMX270 && key == 0x0a) signal = Signal::Power;
                    break;
                case lon::Kind::NvUpdate:
                case lon::Kind::NvPollReply:
                    if (key != 0x100) signal = selectorSignal(key); // System time setting.
                    break;
                case lon::Kind::ConfigReply:
                    if (message.unicast) observeConfig(message, now);
                    break;
                case lon::Kind::DeviceId:
                    if (configuredProfile == Profile::Auto) {
                        const Profile detected = identify(message.data);
                        if (profile != Profile::Auto && profile != detected) {
                            memset(configurations, 0, sizeof configurations);
                            for (auto& request : requests) request.used = false;
                        }
                        profile = detected;
                    }
                    break;
                default: break;
            }
        }
        return decode(signal, profile == Profile::PMX270, message.data, message.len, reading);
    }
};
}
