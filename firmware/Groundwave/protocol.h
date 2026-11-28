// Groundwave over-the-air frame format (protocol v4, encrypted).
// Header-only and hardware-independent so it can be unit-tested
// (see firmware/test/test_protocol). Crypto lives in frame_crypto.h.
//
//   Frame = header (18 B, authenticated, cleartext)
//         + ciphertext of inner (3 B + payload)
//         + GCM tag (16 B)
//
//   header  byte 0-1   magic 'G','W'
//           byte 2     protocol version (4)
//           byte 3     network id
//           byte 4     from address
//           byte 5     to address (0xFF = everyone)
//           byte 6-9   sender boot counter      (LE, persisted, only goes up)
//           byte 10-13 sender frame counter     (LE, +1 per frame, never repeats in a boot)
//           byte 14-17 receiver boot counter as last seen by the sender (session binding)
//   inner   byte 0     packet type
//           byte 1-2   message id (LE)
//           byte 3..   payload (UTF-8 text / node name), up to kMaxPayload bytes
//
// Nonce (12 B) = from | to | boot | counter | 'G' 'W'  -> unique per (key, sender).
//
// Hello payload: "<name>" or "<name>\x1F<4 hex seen id>" so a lost Seen
// packet is repaired by the next presence beacon.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace gw {

constexpr uint8_t kMagic0 = 'G';
constexpr uint8_t kMagic1 = 'W';
constexpr uint8_t kProtocolVersion = 4;
constexpr uint8_t kBroadcast = 0xFF;
constexpr size_t kHeaderSize = 18;
constexpr size_t kInnerHeader = 3;
constexpr size_t kTagSize = 16;
constexpr size_t kNonceSize = 12;
constexpr size_t kMaxFrame = 250;  // ESP-NOW v1 limit
constexpr size_t kOverhead = kHeaderSize + kInnerHeader + kTagSize;
constexpr size_t kMaxPayload = kMaxFrame - kOverhead;  // 213

enum class PacketType : uint8_t {
  Data   = 1,  // chat message, must be ACKed
  Ack    = 2,  // delivery confirmation for Data (id = Data id)
  Hello  = 3,  // presence beacon, payload = node name (+ seen id)
  Ping   = 4,  // range test, id = sequence
  Pong   = 5,  // range test reply
  Typing = 6,  // id 1 = typing, 0 = stopped (no ACK, refreshed while typing)
  Seen   = 7,  // id = wire id of the newest message the peer has displayed
};

inline bool isKnownType(uint8_t t) { return t >= 1 && t <= 7; }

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

struct FrameHeader {
  uint8_t netId = 0;
  uint8_t from = 0;
  uint8_t to = 0;
  uint32_t boot = 0;
  uint32_t counter = 0;
  uint32_t rxBoot = 0;
};

inline void putU32(uint8_t* p, uint32_t v) {
  p[0] = (uint8_t)v;
  p[1] = (uint8_t)(v >> 8);
  p[2] = (uint8_t)(v >> 16);
  p[3] = (uint8_t)(v >> 24);
}

inline uint32_t getU32(const uint8_t* p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

inline void writeHeader(const FrameHeader& h, uint8_t* out) {
  out[0] = kMagic0;
  out[1] = kMagic1;
  out[2] = kProtocolVersion;
  out[3] = h.netId;
  out[4] = h.from;
  out[5] = h.to;
  putU32(out + 6, h.boot);
  putU32(out + 10, h.counter);
  putU32(out + 14, h.rxBoot);
}

// Parses the cleartext header. false = not a Groundwave v4 frame or bad size.
inline bool readHeader(const uint8_t* in, size_t n, FrameHeader& h) {
  if (n < kOverhead || n > kMaxFrame) return false;
  if (in[0] != kMagic0 || in[1] != kMagic1 || in[2] != kProtocolVersion) return false;
  h.netId = in[3];
  h.from = in[4];
  h.to = in[5];
  h.boot = getU32(in + 6);
  h.counter = getU32(in + 10);
  h.rxBoot = getU32(in + 14);
  return true;
}

inline void buildNonce(const FrameHeader& h, uint8_t nonce[kNonceSize]) {
  nonce[0] = h.from;
  nonce[1] = h.to;
  putU32(nonce + 2, h.boot);
  putU32(nonce + 6, h.counter);
  nonce[10] = kMagic0;
  nonce[11] = kMagic1;
}

// inner = type | id | payload. Returns its length.
inline size_t encodeInner(const Packet& p, uint8_t* out) {
  out[0] = (uint8_t)p.type;
  out[1] = (uint8_t)(p.id & 0xFF);
  out[2] = (uint8_t)(p.id >> 8);
  memcpy(out + kInnerHeader, p.payload, p.len);
  return kInnerHeader + p.len;
}

inline bool decodeInner(const uint8_t* in, size_t n, const FrameHeader& h, Packet& p) {
  if (n < kInnerHeader || n > kInnerHeader + kMaxPayload || !isKnownType(in[0])) return false;
  p.type = (PacketType)in[0];
  p.id = (uint16_t)(in[1] | (in[2] << 8));
  p.len = (uint8_t)(n - kInnerHeader);
  memcpy(p.payload, in + kInnerHeader, p.len);
  p.netId = h.netId;
  p.from = h.from;
  p.to = h.to;
  return true;
}

// Anti-replay: accepts each (boot, counter) at most once. Counters may arrive
// slightly out of order (64-frame window); anything older, repeated, or from
// an earlier boot is refused. check() is read-only; call commit() only after
// the frame authenticated, so forged frames can't move the window.
class ReplayWindow {
 public:
  bool check(uint32_t boot, uint32_t counter) const {
    if (!has_ || boot > boot_) return true;
    if (boot < boot_) return false;
    if (counter > high_) return true;
    uint32_t diff = high_ - counter;
    if (diff >= 64) return false;
    return !(mask_ & (1ULL << diff));
  }

  void commit(uint32_t boot, uint32_t counter) {
    if (!has_ || boot > boot_) {
      has_ = true;
      boot_ = boot;
      high_ = counter;
      mask_ = 1;
      return;
    }
    if (counter > high_) {
      uint32_t shift = counter - high_;
      mask_ = shift >= 64 ? 0 : (mask_ << shift);
      mask_ |= 1;
      high_ = counter;
    } else {
      mask_ |= 1ULL << (high_ - counter);
    }
  }

  void reset() { has_ = false; }

 private:
  bool has_ = false;
  uint32_t boot_ = 0;
  uint32_t high_ = 0;
  uint64_t mask_ = 0;
};

// Remembers recently seen (from, id) message ids so a retransmission whose ACK
// was lost is not shown twice (retransmissions are new frames, so the replay
// window alone does not catch them).
template <size_t N>
class DedupeWindow {
 public:
  explicit DedupeWindow(uint32_t windowMs = 60000) : windowMs_(windowMs) {}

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

}  // namespace gw
