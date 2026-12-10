#pragma once
#include "BioWin.h"
#include "LonDiscovery.h"

namespace biowin {
struct ClockStamp {
    uint8_t bytes[7];
};

// Compare local calendar times directly. SNVT_time_stamp carries no UTC offset.
inline int64_t civilSeconds(const uint8_t* d) {
    const int year = lon::be(d), month = d[2];
    const int priorYear = year - (month < 3);
    const int days = 365 * priorYear + priorYear / 4 - priorYear / 100 + priorYear / 400
                     + (153 * (month + (month < 3 ? 9 : -3)) + 2) / 5 + d[3] - 1;
    return int64_t(days) * 86400 + d[4] * 3600 + d[5] * 60 + d[6];
}

inline bool clockAgrees(const uint8_t* d, size_t len, const ClockStamp& reference) {
    if (!validClock(d, len)) return false;
    const int64_t diff = civilSeconds(d) - civilSeconds(reference.bytes);
    return diff >= -5 && diff <= 5;
}

class ActiveLon {
public:
    enum class ClockStage { Idle, Queued, CheckTime, CheckBinding, Write, ReadBack,
                            Current, Verified, TimedOut, InvalidBinding, Unverified };

private:
    static constexpr uint32_t replyTimeout = 800, minSpacing = 1000, clockTimeout = 15000;
    static constexpr uint8_t clockInput = 0x02; // BioWIN 3.22 nviTimeSet (LonScan).
    static constexpr uint16_t clockSelector = 0x100;
    enum class Request { None, Value, Clock, Binding, Discovery };

    const lon::NodeLink link;
    ClockStage stage = ClockStage::Idle;
    Request pending = Request::None;
    uint8_t nextTransaction = 0, pendingTransaction = 0, pendingIndex = 0, nextSignal = 0;
    unsigned nextExtraIndex = 0;
    bool preferExtra = false;
    uint32_t lastSent = 0, startedAt = 0, lastProbeAt = 0;
    lon::Probe pendingProbe;

    struct NoExtraReads { int operator()(unsigned) const { return -1; } };

    void expireRequest() {
        if (pending == Request::Clock) {
            stage = stage == ClockStage::ReadBack ? ClockStage::Unverified : ClockStage::TimedOut;
        } else if (pending == Request::Binding) {
            stage = ClockStage::InvalidBinding;
        }
        pending = Request::None;
    }

public:
    explicit ActiveLon(lon::NodeLink link) : link(link) {}
    ClockStage clockStage() const { return stage; }
    bool clockBusy() const { return stage >= ClockStage::Queued && stage <= ClockStage::ReadBack; }
    bool clockOK() const { return stage == ClockStage::Current || stage == ClockStage::Verified; }
    void queueClock() { if (!clockBusy()) stage = ClockStage::Queued; }

    void observe(const lon::Message& message, uint32_t now, const ClockStamp* reference) {
        if (pending == Request::None || now - lastSent >= replyTimeout ||
            !message.unicast || message.priority || message.domain != link.domain ||
            message.sourceSubnet != link.subnet ||
            message.destination != link.source || message.destinationSubnet != link.sourceSubnet ||
            message.transaction != pendingTransaction) return;

        if (pending == Request::Discovery) {
            if (message.source == pendingProbe.node && pendingProbe.answeredBy(message))
                pending = Request::None;
            return;
        }
        if (message.source != link.node) return;

        if (pending == Request::Binding) {
            if (message.kind != lon::Kind::ConfigReply) return;
            const uint8_t* d = message.data;
            // Confirm an unauthenticated input with the documented time-setting selector.
            const bool valid = (lon::be(d) & 0x7fff) == clockSelector && !(d[2] & 0x10);
            stage = valid ? ClockStage::Write : ClockStage::InvalidBinding;
        } else {
            if (message.kind != lon::Kind::FetchReply || message.key != pendingIndex) return;
            if (pending == Request::Clock) {
                const bool agrees = reference && clockAgrees(message.data, message.len, *reference);
                if (stage == ClockStage::ReadBack) {
                    stage = agrees ? ClockStage::Verified : ClockStage::Unverified;
                } else if (message.len != 7 || !reference) {
                    stage = ClockStage::TimedOut;
                } else {
                    stage = agrees ? ClockStage::Current : ClockStage::CheckBinding;
                }
            }
        }
        pending = Request::None;
    }

    template<class Fresh, class Send, class Extra = NoExtraReads>
    void poll(uint32_t now, bool busActive, const ClockStamp* reference, const Listener& listener,
              Fresh fresh, Send send, Extra extra = {}, lon::Discovery* discovery = nullptr,
              bool moduleRequested = false) {
        if (pending != Request::None && now - lastSent >= replyTimeout) expireRequest();
        if (stage == ClockStage::Queued && reference) {
            startedAt = now;
            stage = ClockStage::CheckTime;
        }
        if (clockBusy() && stage != ClockStage::Queued && now - startedAt >= clockTimeout) {
            if (pending != Request::Value) pending = Request::None;
            stage = stage == ClockStage::ReadBack ? ClockStage::Unverified : ClockStage::TimedOut;
        }
        if (!busActive || pending != Request::None || now - lastSent < minSpacing) return;

        uint8_t frame[16];
        if (stage == ClockStage::Write) {
            if (reference && send(frame, lon::clockUpdate(frame, link, clockSelector, reference->bytes))) {
                lastSent = now;
                stage = ClockStage::ReadBack;
            }
            return;
        }

        Request request = Request::Value;
        int index = -1;
        uint8_t command = 0x73;
        bool extraRead = false;
        if (stage == ClockStage::CheckTime || stage == ClockStage::ReadBack) {
            request = Request::Clock;
            index = listener.pollIndex(Signal::Clock);
            if (!index) return;
        } else if (stage == ClockStage::CheckBinding) {
            request = Request::Binding;
            index = clockInput;
            command = 0x68;
        } else {
            if (discovery && now - lastProbeAt >= 2500) {
                const auto probe = discovery->next(now, moduleRequested);
                if (probe.node) {
                    if (send(frame, probe.build(frame, link, nextTransaction))) {
                        discovery->sent(probe, now);
                        lastSent = lastProbeAt = now;
                        pending = Request::Discovery;
                        pendingProbe = probe;
                        pendingTransaction = nextTransaction;
                        nextTransaction = (nextTransaction + 1) & 0x0f;
                    }
                    return;
                }
            }
            if (preferExtra) {
                index = extra(nextExtraIndex);
                extraRead = index >= 0;
            }
            if (index < 0) {
                for (unsigned i = 0; i < unsigned(Signal::Count); ++i) {
                    const Signal signal = Signal(nextSignal);
                    const uint8_t candidate = listener.pollIndex(signal);
                    nextSignal = (nextSignal + 1) % unsigned(Signal::Count);
                    if (candidate && !fresh(signal)) {
                        index = candidate;
                        break;
                    }
                }
            }
            if (index < 0 && !preferExtra) {
                index = extra(nextExtraIndex);
                extraRead = index >= 0;
            }
        }
        if (index < 0 || index >= 255 ||
            !send(frame, lon::nvRequest(frame, link, command, uint8_t(index), nextTransaction))) return;
        if (extraRead) nextExtraIndex = unsigned(index) + 1;
        if (request == Request::Value) preferExtra = !extraRead;
        lastSent = now;
        pending = request;
        pendingIndex = uint8_t(index);
        pendingTransaction = nextTransaction;
        nextTransaction = (nextTransaction + 1) & 0x0f;
    }
};
}
