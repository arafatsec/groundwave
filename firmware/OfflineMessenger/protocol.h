// Over-the-air packet format. Header-only and hardware-independent so it can be
// unit-tested (see firmware/test/test_protocol).
//
//   byte 0-1  magic 'O','M'
//   byte 2    protocol version
//   byte 3    network id
//   byte 4    from address
//   byte 5    to address (0xFF = everyone)
//   byte 6    packet type
//   byte 7-8  message id (little endian)
//   byte 9..  payload (UTF-8 text / node name), up to kMaxPayload bytes
//
// Hello payload: "<name>" or "<name>\x1F<4 hex seen id>" so a lost Seen
// packet is repaired by the next presence beacon.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace om {

constexpr uint8_t kMagic0 = 'O';
constexpr uint8_t kMagic1 = 'M';
constexpr uint8_t kProtocolVersion = 2;
constexpr uint8_t kBroadcast = 0xFF;
constexpr size_t kHeaderSize = 9;
constexpr size_t kMaxFrame = 250;                    // ESP-NOW v1 limit
constexpr size_t kMaxPayload = kMaxFrame - kHeaderSize;

enum class PacketType : uint8_t {
  Data  = 1,   // chat message, must be ACKed
  Ack   = 2,   // delivery confirmation for Data (id = Data id)
  Hello = 3,   // presence beacon, payload = node name
  Ping  = 4,   // range test, id = sequence
  Pong  = 5,   // range test reply
  Typing = 6,  // id 1 = typing, 0 = stopped (no ACK, refreshed while typing)
  Seen  = 7,   // id = wire id of the newest message the peer has displayed
};

struct Packet {
  PacketType type = PacketType::Data;
  uint8_t netId = 0;
  uint8_t from = 0;
  uint8_t to = 0;
  uint16_t id = 0;
  uint8_t len = 0;
  uint8_t payload[kMaxPayload] = {};

  void setPayload(const char* s, size_t n) {
    if (n > kMaxPayload) n = kMaxPayload;
    memcpy(payload, s, n);
    len = (uint8_t)n;
  }
};

inline bool isKnownType(uint8_t t) { return t >= 1 && t <= 7; }

// Returns bytes written, or 0 if the buffer is too small.
inline size_t encode(const Packet& p, uint8_t* out, size_t cap) {
  size_t n = kHeaderSize + p.len;
  if (cap < n || p.len > kMaxPayload) return 0;
  out[0] = kMagic0;
  out[1] = kMagic1;
  out[2] = kProtocolVersion;
  out[3] = p.netId;
  out[4] = p.from;
  out[5] = p.to;
  out[6] = (uint8_t)p.type;
  out[7] = (uint8_t)(p.id & 0xFF);
  out[8] = (uint8_t)(p.id >> 8);
  memcpy(out + kHeaderSize, p.payload, p.len);
  return n;
}

// Returns false for anything that is not a valid packet of our protocol.
inline bool decode(const uint8_t* in, size_t n, Packet& p) {
  if (n < kHeaderSize || n > kMaxFrame) return false;
  if (in[0] != kMagic0 || in[1] != kMagic1 || in[2] != kProtocolVersion) return false;
  if (!isKnownType(in[6])) return false;
  p.netId = in[3];
  p.from = in[4];
  p.to = in[5];
  p.type = (PacketType)in[6];
  p.id = (uint16_t)(in[7] | (in[8] << 8));
  p.len = (uint8_t)(n - kHeaderSize);
  memcpy(p.payload, in + kHeaderSize, p.len);
  return true;
}

// Remembers recently seen (from, id) pairs so a retransmission whose ACK was
// lost is not shown twice.
template <size_t N>
class DedupeWindow {
 public:
  explicit DedupeWindow(uint32_t windowMs = 60000) : windowMs_(windowMs) {}

  // true if already seen inside the window; otherwise records it and returns false.
  bool seen(uint8_t from, uint16_t id, uint32_t nowMs) {
    for (size_t i = 0; i < N; i++) {
      if (used_[i] && from_[i] == from && id_[i] == id && nowMs - at_[i] < windowMs_) return true;
    }
    from_[next_] = from;
    id_[next_] = id;
    at_[next_] = nowMs;
    used_[next_] = true;
    next_ = (next_ + 1) % N;
    return false;
  }

  void clear() { memset(used_, 0, sizeof(used_)); }

 private:
  uint32_t windowMs_;
  uint8_t from_[N] = {};
  uint16_t id_[N] = {};
  uint32_t at_[N] = {};
  bool used_[N] = {};
  size_t next_ = 0;
};

}  // namespace om
