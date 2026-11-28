// Link security: every radio frame is encrypted and authenticated with
// AES-256-GCM using a key derived from the shared network key (settings).
//
// Protects against:
//   - eavesdropping (all content, names, typing/seen signals are encrypted)
//   - forged or modified frames (GCM tag over header + body)
//   - replay of recorded frames (per-sender boot+frame counters, 64-frame window)
//   - replay across reboots (frames are bound to the receiver's boot counter)
// See docs/security.md for the full threat model.
#pragma once
#include <Arduino.h>
#include "protocol.h"

bool   secureBegin();   // derive key, bump the persistent boot counter
size_t secureSeal(const gw::Packet& p, uint8_t* out, size_t cap);
// Returns true only for authentic, fresh frames from our peer on our network.
bool   secureOpen(const uint8_t* in, size_t n, gw::Packet& p);

uint32_t secureRejectedCount();   // forged / tampered / replayed frames dropped
uint32_t secureBootCounter();
bool     secureUsingDefaultKey();
