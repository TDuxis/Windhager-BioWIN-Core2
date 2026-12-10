#pragma once
#include "Protocol.h"
#include <math.h>

namespace lon {
constexpr unsigned lastNode = 127, moduleValues = 5;

struct ModuleProfile {
    uint64_t program;
    const char* name;
    int function;
    uint8_t indices[moduleValues];
};

// Exact program IDs and NV indices from the Windhager XIFs in LonScan v0.4.2.
// UML: outdoor, flow, flow setpoint, pump, mixer. B-PLM: buffer top.
constexpr ModuleProfile moduleProfiles[] = {
    {0x90010010010A0588ULL, "UML C1", 14, {25, 35, 34, 36, 37}},
    {0x9001001D010A0506ULL, "UML/Z", 14, {19, 31, 29, 33, 35}},
    {0x9001001C010A050EULL, "UML+", 14, {21, 32, 31, 33, 34}},
    {0x9001001C010A0532ULL, "UML+", 14, {21, 32, 31, 33, 34}},
    {0x9001001C010A0535ULL, "UML+", 14, {24, 35, 34, 36, 37}},
    {0x9001001C010A0536ULL, "UML+", 14, {24, 35, 34, 36, 37}},
    {0x9001001C020A0503ULL, "B-PLM+", 16, {14}},
    {0x9001001C020A0532ULL, "B-PLM+", 16, {15}},
    {0x9001001C020A0536ULL, "B-PLM+", 16, {16}},
    {0x9001001C020A0580ULL, "B-PLM+", 16, {16}},
    {0x9001001C030A0503ULL, "WVF+", -1, {}},
    {0x9001001C030A0533ULL, "WVF+", -1, {}},
    {0x9001001C030A0537ULL, "WVF+", -1, {}},
    {0x9001001C030A0580ULL, "WVF+", -1, {}},
    {0x90004014000A0507ULL, "ZSP", -1, {}},
    {0x90004014000A0504ULL, "ZSP", -1, {}},
    {0x9FFFFFAA55030520ULL, "InfoWIN", -1, {}},
    {0x9FFFFFAA55030522ULL, "InfoWIN", -1, {}},
    {0x9FFFFFAA55030523ULL, "InfoWIN", -1, {}},
    {0x9FFFFFAA55030525ULL, "InfoWIN", -1, {}},
};

inline const ModuleProfile* moduleProfile(uint64_t program) {
    for (const auto& module : moduleProfiles) if (module.program == program) return &module;
    return nullptr;
}

struct ModuleBinding {
    uint8_t address;
    const char* name;
    uint64_t profile;
    int outdoorSelector, flowTargetSelector;
};

struct ModuleValue {
    uint32_t updatedAt = 0, requestedAt = 0;
    float value = NAN;

    bool fresh(uint32_t now) const { return updatedAt && now - updatedAt < 120000; }
};

struct NodeInfo {
    uint64_t program = 0, neuron = 0;
    uint32_t frames = 0, seenAt = 0, identifiedAt = 0;
    bool statusReply = false;
    const ModuleBinding* binding = nullptr;
    ModuleValue values[moduleValues];

    const ModuleProfile* profile() const {
        if (program) return moduleProfile(program);
        return binding ? moduleProfile(binding->profile) : nullptr;
    }

    const char* name() const {
        if (const auto* known = profile()) return known->name;
        return !program && binding ? binding->name : nullptr;
    }
};

struct Probe {
    enum class Type { Status, Identify, Fetch };
    uint8_t node = 0;
    Type type = Type::Status;
    uint8_t index = 0, point = 0;

    size_t build(uint8_t* frame, NodeLink link, uint8_t transaction) const {
        link.node = node;
        if (type == Type::Identify) return nvRequest(frame, link, 0x61, 1, transaction);
        if (type == Type::Fetch) return nvRequest(frame, link, 0x73, index, transaction);
        return request(frame, link, 0x51, transaction);
    }

    bool answeredBy(const Message& message) const {
        switch (type) {
            case Type::Status: return message.kind == Kind::StatusReply ||
                (message.kind == Kind::DiscoveryRejected && message.key == 0x11);
            case Type::Identify: return message.kind == Kind::DeviceId ||
                (message.kind == Kind::DiscoveryRejected && message.key == 0x01);
            case Type::Fetch: return message.kind == Kind::FetchReply && message.key == index;
        }
        return false;
    }
};

class Discovery {
    static constexpr uint32_t scanInterval = 900000, valueInterval = 45000;
    const NodeLink link;
    NodeInfo nodes[lastNode + 1];
    unsigned nextAddress = 1, valueCursor = 0;
    bool scanStarted = false, scanRunning = false;
    bool preferValues = false;

    bool isPeer(uint8_t node) const { return node && node <= lastNode && node != link.source; }

    Probe moduleProbe(uint32_t now) const {
        constexpr unsigned slots = lastNode * moduleValues;
        for (unsigned offset = 0; offset < slots; ++offset) {
            const unsigned slot = (valueCursor + offset) % slots;
            const unsigned node = 1 + slot / moduleValues;
            const unsigned point = slot % moduleValues;
            const auto& peer = nodes[node];
            const auto* profile = peer.profile();
            if (!peer.frames || !profile || !profile->indices[point] ||
                now - peer.seenAt >= scanInterval) continue;
            const auto& value = peer.values[point];
            if ((value.requestedAt && now - value.requestedAt < valueInterval) ||
                (value.updatedAt && now - value.updatedAt < valueInterval)) continue;
            Probe probe;
            probe.node = uint8_t(node);
            probe.type = Probe::Type::Fetch;
            probe.index = profile->indices[point];
            probe.point = uint8_t(point);
            return probe;
        }
        return {};
    }

    static float decodeModuleValue(const ModuleProfile& profile, unsigned point, const Message& msg) {
        if (profile.function == 14 && point == 3)
            return msg.len == 1 && msg.data[0] <= 200 ? float(msg.data[0] != 0) : NAN;
        if (msg.len != 2 || be(msg.data) == 0x7fff) return NAN;
        return int16_t(be(msg.data)) / (profile.function == 14 && point == 4 ? 200.f : 100.f);
    }

public:
    explicit Discovery(NodeLink settings) : link(settings) {}

    const NodeInfo& node(unsigned address) const { return nodes[address]; }
    unsigned scannedThrough() const { return nextAddress - 1; }
    bool scanComplete() const { return scanStarted && !scanRunning; }

    void bindModule(const ModuleBinding& binding) {
        if (isPeer(binding.address) && binding.address != link.node)
            nodes[binding.address].binding = &binding;
    }

    void startScan() {
        if (scanRunning) return;
        scanStarted = scanRunning = true;
        nextAddress = 1;
        preferValues = false;
        for (auto& peer : nodes) peer.identifiedAt = 0;
    }

    void track(const Message& header, uint32_t now) {
        if (header.domain != link.domain || header.sourceSubnet != link.subnet ||
            !isPeer(header.source)) return;
        auto& peer = nodes[header.source];
        peer.seenAt = now;
        if (peer.frames < UINT32_MAX) ++peer.frames;
    }

    void observe(const Message& msg, uint32_t now) {
        if (msg.domain != link.domain || msg.sourceSubnet != link.subnet || !isPeer(msg.source)) return;
        auto& peer = nodes[msg.source];
        if (msg.kind == Kind::StatusReply) peer.statusReply = true;
        if (msg.kind == Kind::DeviceId && msg.len == 8 && msg.neuronId) {
            uint64_t program = 0;
            for (unsigned i = 0; i < 8; ++i) program = (program << 8) | msg.data[i];
            uint64_t neuron = 0;
            for (unsigned i = 0; i < 6; ++i) neuron = (neuron << 8) | msg.neuronId[i];
            if (program != peer.program || neuron != peer.neuron) {
                for (auto& value : peer.values) value = ModuleValue{};
                peer.program = program;
                peer.neuron = neuron;
            }
        }
        const auto* profile = peer.profile();
        if (!profile) return;
        unsigned point = moduleValues;
        if (msg.kind == Kind::FetchReply) {
            for (unsigned i = 0; i < moduleValues; ++i) {
                if (!profile->indices[i] || profile->indices[i] != msg.key) continue;
                point = i;
                break;
            }
        } else if (msg.kind == Kind::NvUpdate && peer.binding && profile->program == peer.binding->profile) {
            if (msg.key == peer.binding->outdoorSelector) point = 0;
            else if (msg.key == peer.binding->flowTargetSelector) point = 2;
        }
        if (point == moduleValues) return;
        auto& value = peer.values[point];
        value.value = decodeModuleValue(*profile, point, msg);
        value.updatedAt = now;
    }

    Probe next(uint32_t now, bool moduleRequested = false) {
        if (!scanRunning) return scanStarted || moduleRequested ? moduleProbe(now) : Probe{};

        // Query ID is read-only. A commissioned node may answer only when its
        // respond-to-query bit has already been enabled by a network manager.
        for (unsigned node = 1; node <= lastNode; ++node) {
            const auto& peer = nodes[node];
            if (node == link.node || !peer.frames || peer.program ||
                now - peer.seenAt >= scanInterval ||
                (peer.identifiedAt && now - peer.identifiedAt < scanInterval)) continue;
            Probe probe;
            probe.node = uint8_t(node);
            probe.type = Probe::Type::Identify;
            return probe;
        }
        if (preferValues) {
            const auto probe = moduleProbe(now);
            if (probe.node) return probe;
        }
        while (nextAddress <= lastNode && (!isPeer(uint8_t(nextAddress)) ||
               nextAddress == link.node || (nodes[nextAddress].frames &&
               now - nodes[nextAddress].seenAt < scanInterval))) ++nextAddress;
        if (nextAddress <= lastNode) {
            Probe probe;
            probe.node = uint8_t(nextAddress);
            return probe;
        }
        scanRunning = false;
        return preferValues ? Probe{} : moduleProbe(now);
    }

    void sent(Probe probe, uint32_t now) {
        switch (probe.type) {
            case Probe::Type::Status:
                ++nextAddress;
                preferValues = true;
                break;
            case Probe::Type::Identify: nodes[probe.node].identifiedAt = now; break;
            case Probe::Type::Fetch:
                nodes[probe.node].values[probe.point].requestedAt = now;
                valueCursor = (probe.node - 1) * moduleValues + probe.point + 1;
                preferValues = false;
                break;
        }
    }
};
}
