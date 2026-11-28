// AES-256-GCM sealing/opening of Groundwave frames (see protocol.h for the
// layout). Header-only so the unit tests can exercise it with a fixed key.
// The cleartext header is authenticated as GCM additional data, so changing
// any header byte (addresses, counters, session) makes the frame invalid.
#pragma once
#include <mbedtls/gcm.h>
#include "protocol.h"

namespace gw {

// Returns the frame length, or 0 on error.
inline size_t sealFrame(mbedtls_gcm_context* gcm, const FrameHeader& h, const Packet& p, uint8_t* out, size_t cap) {
  size_t innerLen = kInnerHeader + p.len;
  size_t n = kHeaderSize + innerLen + kTagSize;
  if (p.len > kMaxPayload || cap < n) return 0;
  writeHeader(h, out);
  uint8_t plain[kInnerHeader + kMaxPayload];
  encodeInner(p, plain);
  uint8_t nonce[kNonceSize];
  buildNonce(h, nonce);
  int rc = mbedtls_gcm_crypt_and_tag(gcm, MBEDTLS_GCM_ENCRYPT, innerLen, nonce, kNonceSize, out, kHeaderSize, plain,
                                     out + kHeaderSize, kTagSize, out + kHeaderSize + innerLen);
  memset(plain, 0, sizeof(plain));
  return rc == 0 ? n : 0;
}

// Verifies and decrypts. false = malformed, forged, tampered, or wrong key.
inline bool openFrame(mbedtls_gcm_context* gcm, const uint8_t* in, size_t n, FrameHeader& h, Packet& p) {
  if (!readHeader(in, n, h)) return false;
  size_t innerLen = n - kHeaderSize - kTagSize;
  uint8_t plain[kInnerHeader + kMaxPayload];
  uint8_t nonce[kNonceSize];
  buildNonce(h, nonce);
  int rc = mbedtls_gcm_auth_decrypt(gcm, innerLen, nonce, kNonceSize, in, kHeaderSize, in + kHeaderSize + innerLen,
                                    kTagSize, in + kHeaderSize, plain);
  bool ok = rc == 0 && decodeInner(plain, innerLen, h, p);
  memset(plain, 0, sizeof(plain));
  return ok;
}

}  // namespace gw
