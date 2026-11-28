#include "secure.h"
#include <Preferences.h>
#include <mbedtls/gcm.h>
#include <mbedtls/md.h>
#include <mbedtls/pkcs5.h>
#include "config.h"
#include "frame_crypto.h"
#include "settings.h"

namespace {

mbedtls_gcm_context gcm;
bool ready = false;

uint32_t myBoot = 0;      // persistent, increments every boot
uint32_t txCounter = 0;   // per boot, never repeats
uint32_t peerBoot = 0;    // learned from the peer's authentic frames
gw::ReplayWindow window;  // peer's (boot, counter) pairs already accepted
uint32_t rejected = 0;

constexpr uint32_t kKdfIterations = 4096;

}  // namespace

bool secureBegin() {
  // Boot counter lives in its own namespace so a factory reset never rewinds it
  // (rewinding would let old frames look fresh again).
  Preferences p;
  p.begin("gwsec", false);
  myBoot = p.getUInt("boot", 0) + 1;
  p.putUInt("boot", myBoot);
  p.end();

  // key = PBKDF2-HMAC-SHA256(network key, "groundwave/v4/net<id>", 4096) -> 256 bit
  String salt = "groundwave/v4/net" + String(settings.networkId);
  uint8_t key[32];
  uint32_t t0 = millis();
  int rc = mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256, (const uint8_t*)settings.netKey.c_str(),
                                         settings.netKey.length(), (const uint8_t*)salt.c_str(), salt.length(),
                                         kKdfIterations, sizeof(key), key);
  mbedtls_gcm_init(&gcm);
  if (rc == 0) rc = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, 256);
  memset(key, 0, sizeof(key));
  ready = rc == 0;
  Serial.printf("[SEC] AES-256-GCM %s (key derived in %lu ms, boot #%lu)%s\n", ready ? "ready" : "FAILED",
                (unsigned long)(millis() - t0), (unsigned long)myBoot,
                secureUsingDefaultKey() ? "  WARNING: default network key, set your own" : "");
  return ready;
}

size_t secureSeal(const gw::Packet& p, uint8_t* out, size_t cap) {
  if (!ready) return 0;
  gw::FrameHeader h;
  h.netId = p.netId;
  h.from = p.from;
  h.to = p.to;
  h.boot = myBoot;
  h.counter = ++txCounter;
  h.rxBoot = peerBoot;
  return gw::sealFrame(&gcm, h, p, out, cap);
}

bool secureOpen(const uint8_t* in, size_t n, gw::Packet& p) {
  if (!ready) return false;
  gw::FrameHeader h;
  if (!gw::readHeader(in, n, h)) return false;  // not a Groundwave frame: ignore quietly
  if (h.netId != settings.networkId || h.from != settings.peerAddr) return false;  // other network
  if (h.to != settings.nodeAddr && h.to != gw::kBroadcast) return false;

  if (!window.check(h.boot, h.counter)) {  // replayed or stale
    rejected++;
    return false;
  }
  if (!gw::openFrame(&gcm, in, n, h, p)) {  // forged, tampered, or wrong key
    rejected++;
    return false;
  }
  // Frames must be addressed to *this* boot of ours. Only presence beacons are
  // accepted without it, because that is how the peer learns our boot counter.
  if (h.rxBoot != myBoot && p.type != gw::PacketType::Hello) return false;

  window.commit(h.boot, h.counter);
  peerBoot = h.boot;
  return true;
}

uint32_t secureRejectedCount() { return rejected; }

uint32_t secureBootCounter() { return myBoot; }

bool secureUsingDefaultKey() { return settings.netKey == DEFAULT_NET_KEY; }
