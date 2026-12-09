#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
namespace lon {
inline uint16_t crc(const uint8_t* p,size_t n){uint16_t c=0xffff;while(n--){c^=uint16_t(*p++)<<8;for(int i=0;i<8;i++)c=(c&0x8000)?(c<<1)^0x1021:c<<1;}return c^0xffff;}
inline uint16_t be(const uint8_t*p){return uint16_t(p[0])<<8|p[1];}
inline bool valid(const uint8_t*p,size_t n){return n>=8&&crc(p,n-2)==be(p+n-2);}
struct NodeLink { uint8_t node, source, domain, subnet, sourceSubnet; };

inline size_t request(uint8_t* frame, NodeLink link, uint8_t command, uint8_t transaction) {
    const uint8_t bytes[] = {1, 0x19, link.sourceSubnet, uint8_t(0x80 | link.source), link.subnet,
                             uint8_t(0x80 | link.node), link.domain, uint8_t(transaction & 15),
                             command};
    memcpy(frame, bytes, sizeof bytes);
    return sizeof bytes;
}

inline size_t nvRequest(uint8_t* frame, NodeLink link, uint8_t command, uint8_t index,
                        uint8_t transaction) {
    const size_t size = request(frame, link, command, transaction);
    frame[size] = index;
    return size + 1;
}

inline size_t clockUpdate(uint8_t* frame, NodeLink link, uint16_t selector, const uint8_t* stamp) {
    const uint8_t header[] = {1, 0x39, link.sourceSubnet, uint8_t(0x80 | link.source), link.subnet,
                              uint8_t(0x80 | link.node), link.domain,
                              uint8_t(0x80 | (selector >> 8)), uint8_t(selector)};
    memcpy(frame, header, sizeof header);
    memcpy(frame + sizeof header, stamp, 7);
    return sizeof header + 7;
}
enum class Kind { NvUpdate, NvPollReply, FetchReply, ConfigRequest, ConfigReply,
                  DeviceId, StatusReply, DiscoveryRejected, DapReply, OtherRequest };

struct Message {
    Kind kind = Kind::OtherRequest;
    uint8_t source = 0, sourceSubnet = 0, destination = 0, destinationSubnet = 0;
    uint8_t transaction = 0, domain = 0;
    uint16_t key = 0;
    bool unicast = false, priority = false;
    const uint8_t* data = nullptr;
    size_t len = 0;
    const uint8_t* neuronId = nullptr;
};

inline bool readIndex(const uint8_t*& data, size_t& len, uint16_t& index) {
    if (!len) return false;
    index = *data++;
    --len;
    if (index == 0xff) {
        if (len < 2) return false;
        index = be(data);
        data += 2;
        len -= 2;
    }
    return true;
}

// The caller of readHeader has already verified the CRC. n excludes the CRC.
inline bool readHeader(const uint8_t* p, size_t n, Message& m, size_t& pos) {
    if (n < 6 || (p[1] & 0xc3) != 1) return false; // Classic LON, 1-byte domain.
    const unsigned address = (p[1] >> 2) & 3;
    const unsigned addressLengths[] = {3, 3, 4, 9};
    const bool groupAck = address == 2 && !(p[3] & 0x80);
    pos = 2 + addressLengths[address] + (groupAck ? 2 : 0);
    if (pos >= n) return false;

    m = Message{};
    m.sourceSubnet = p[2];
    m.source = p[3] & 0x7f;
    m.unicast = address == 2 && !groupAck;
    if (m.unicast) {
        m.destinationSubnet = p[4];
        m.destination = p[5] & 0x7f;
    }
    m.priority = (p[0] & 0x80) != 0;
    m.domain = p[pos++];
    return true;
}

inline bool parse(const uint8_t* p, size_t n, Message& m) {
    if (!valid(p, n)) return false;
    n -= 2;
    size_t pos;
    if (!readHeader(p, n, m, pos)) return false;
    if (pos >= n) return false;
    const unsigned format = (p[1] >> 4) & 3;

    bool request = false, reply = false;
    if (format <= 1) {
        const uint8_t header = p[pos++];
        const unsigned service = (header >> 4) & 7;
        m.transaction = header & 0x0f;
        if (service == 5) { // Reminder with message. Skip the member bitmap.
            if (pos == n || p[pos] > 8) return false;
            pos += 1 + p[pos];
        }
        if (format == 1) {
            request = service == 0 || service == 5;
            reply = service == 2;
            if (!request && !reply) return false;
        } else if (service != 0 && service != 1 && service != 5) {
            return false;
        }
    } else if (format != 3) {
        return false;
    }
    if (pos >= n) return false;

    const uint8_t code = p[pos++];
    m.data = p + pos;
    m.len = n - pos;
    if ((code & 0x80) && !request && (reply || !(code & 0x40)) && m.len >= 2) {
        m.kind = reply ? Kind::NvPollReply : Kind::NvUpdate;
        m.key = (uint16_t(code & 0x3f) << 8) | *m.data++;
        --m.len;
        return true;
    }
    if (reply && code == 0x33) {
        m.kind = Kind::FetchReply;
        return readIndex(m.data, m.len, m.key) && m.len;
    }
    if (reply && code == 0x28 && m.len == 3) {
        m.kind = Kind::ConfigReply;
        return true;
    }
    if (reply && code == 0x21 && m.len == 14) {
        m.kind = Kind::DeviceId;
        m.neuronId = m.data;
        m.data += 6; // Neuron ID precedes the 8-byte program ID.
        m.len = 8;
        return true;
    }
    if (reply && code == 0x31 && m.len == 15) {
        m.kind = Kind::StatusReply;
        return true;
    }
    if (reply && (code == 0x01 || code == 0x11) && !m.len) {
        m.kind = Kind::DiscoveryRejected;
        m.key = code;
        return true;
    }
    if (reply && code == 0x0b && m.len >= 3 && m.data[0] == 0x01) {
        m.kind = Kind::DapReply;
        m.key = m.data[1];
        m.data += 2;
        m.len -= 2;
        return true;
    }
    if (!request) return false;
    if (code == 0x68 && readIndex(m.data, m.len, m.key) && !m.len) {
        m.kind = Kind::ConfigRequest;
    }
    return true;
}
}
