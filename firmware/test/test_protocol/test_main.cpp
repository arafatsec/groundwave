// Unit tests for the Groundwave frame format, encryption and anti-replay.
// Runs on a connected ESP32:  pio test -e node_a
#include <Arduino.h>
#include <unity.h>
#include "../../Groundwave/frame_crypto.h"
#include "../../Groundwave/protocol.h"

using namespace gw;

static mbedtls_gcm_context gcmA, gcmB;

static void setKey(mbedtls_gcm_context* g, uint8_t fill) {
  uint8_t key[32];
  memset(key, fill, sizeof(key));
  mbedtls_gcm_init(g);
  mbedtls_gcm_setkey(g, MBEDTLS_CIPHER_ID_AES, key, 256);
}

static Packet samplePacket() {
  Packet p;
  p.type = PacketType::Data;
  p.netId = 18;
  p.from = 1;
  p.to = 2;
  p.id = 0xBEEF;
  const char* text = "Hello, world! \xF0\x9F\x91\x8B";  // includes UTF-8 emoji
  p.setPayload(text, strlen(text));
  return p;
}

static FrameHeader sampleHeader() {
  FrameHeader h;
  h.netId = 18;
  h.from = 1;
  h.to = 2;
  h.boot = 7;
  h.counter = 42;
  h.rxBoot = 3;
  return h;
}

// ------------------------------------------------------------------ framing

void test_header_roundtrip() {
  FrameHeader in = sampleHeader(), out;
  uint8_t buf[kMaxFrame] = {};
  writeHeader(in, buf);
  TEST_ASSERT_EQUAL('G', buf[0]);
  TEST_ASSERT_EQUAL('W', buf[1]);
  TEST_ASSERT_EQUAL(kProtocolVersion, buf[2]);
  TEST_ASSERT_TRUE(readHeader(buf, kOverhead, out));
  TEST_ASSERT_EQUAL(in.netId, out.netId);
  TEST_ASSERT_EQUAL(in.from, out.from);
  TEST_ASSERT_EQUAL(in.to, out.to);
  TEST_ASSERT_EQUAL_UINT32(7, out.boot);
  TEST_ASSERT_EQUAL_UINT32(42, out.counter);
  TEST_ASSERT_EQUAL_UINT32(3, out.rxBoot);
}

void test_header_rejects_garbage() {
  FrameHeader h = sampleHeader(), out;
  uint8_t buf[kMaxFrame + 1] = {};
  writeHeader(h, buf);
  TEST_ASSERT_FALSE(readHeader(buf, kOverhead - 1, out));  // too short
  TEST_ASSERT_FALSE(readHeader(buf, kMaxFrame + 1, out));  // too long
  buf[0] = 'O';
  TEST_ASSERT_FALSE(readHeader(buf, kOverhead, out));      // old "OM" magic
  buf[0] = 'G';
  buf[2] = 3;
  TEST_ASSERT_FALSE(readHeader(buf, kOverhead, out));      // old protocol version
}

void test_nonce_unique_per_counter_and_sender() {
  FrameHeader a = sampleHeader(), b = sampleHeader(), c = sampleHeader();
  b.counter++;
  c.from = 2;
  uint8_t na[kNonceSize], nb[kNonceSize], nc[kNonceSize];
  buildNonce(a, na);
  buildNonce(b, nb);
  buildNonce(c, nc);
  TEST_ASSERT_NOT_EQUAL(0, memcmp(na, nb, kNonceSize));
  TEST_ASSERT_NOT_EQUAL(0, memcmp(na, nc, kNonceSize));
}

void test_max_payload_fits_espnow() {
  TEST_ASSERT_EQUAL(250, kMaxPayload + kOverhead);
  Packet p;
  char big[400];
  memset(big, 'a', sizeof(big));
  p.setPayload(big, sizeof(big));
  TEST_ASSERT_EQUAL(kMaxPayload, p.len);
}

// ------------------------------------------------------------------ encryption

void test_seal_open_roundtrip() {
  Packet in = samplePacket(), out;
  FrameHeader h = sampleHeader(), hOut;
  uint8_t frame[kMaxFrame];
  size_t n = sealFrame(&gcmA, h, in, frame, sizeof(frame));
  TEST_ASSERT_EQUAL(kOverhead + in.len, n);
  TEST_ASSERT_TRUE(openFrame(&gcmA, frame, n, hOut, out));
  TEST_ASSERT_EQUAL(PacketType::Data, out.type);
  TEST_ASSERT_EQUAL_HEX16(0xBEEF, out.id);
  TEST_ASSERT_EQUAL(in.len, out.len);
  TEST_ASSERT_EQUAL_MEMORY(in.payload, out.payload, in.len);
  TEST_ASSERT_EQUAL(1, out.from);
  TEST_ASSERT_EQUAL(2, out.to);
}

void test_ciphertext_hides_plaintext() {
  Packet in = samplePacket();
  FrameHeader h = sampleHeader();
  uint8_t frame[kMaxFrame];
  size_t n = sealFrame(&gcmA, h, in, frame, sizeof(frame));
  bool found = false;  // "Hello" must not appear anywhere in the frame
  for (size_t i = 0; i + 5 <= n; i++) found |= memcmp(frame + i, "Hello", 5) == 0;
  TEST_ASSERT_FALSE(found);
}

void test_tampered_body_rejected() {
  Packet in = samplePacket(), out;
  FrameHeader h = sampleHeader(), hOut;
  uint8_t frame[kMaxFrame];
  size_t n = sealFrame(&gcmA, h, in, frame, sizeof(frame));
  frame[kHeaderSize + 4] ^= 0x01;  // flip one bit of ciphertext
  TEST_ASSERT_FALSE(openFrame(&gcmA, frame, n, hOut, out));
}

void test_tampered_header_rejected() {
  Packet in = samplePacket(), out;
  FrameHeader h = sampleHeader(), hOut;
  uint8_t frame[kMaxFrame];
  size_t n = sealFrame(&gcmA, h, in, frame, sizeof(frame));
  frame[4] = 9;  // pretend to be another sender
  TEST_ASSERT_FALSE(openFrame(&gcmA, frame, n, hOut, out));
  frame[4] = 1;
  frame[10] ^= 0x01;  // change the counter
  TEST_ASSERT_FALSE(openFrame(&gcmA, frame, n, hOut, out));
}

void test_tampered_tag_rejected() {
  Packet in = samplePacket(), out;
  FrameHeader h = sampleHeader(), hOut;
  uint8_t frame[kMaxFrame];
  size_t n = sealFrame(&gcmA, h, in, frame, sizeof(frame));
  frame[n - 1] ^= 0x80;
  TEST_ASSERT_FALSE(openFrame(&gcmA, frame, n, hOut, out));
}

void test_wrong_key_rejected() {
  Packet in = samplePacket(), out;
  FrameHeader h = sampleHeader(), hOut;
  uint8_t frame[kMaxFrame];
  size_t n = sealFrame(&gcmA, h, in, frame, sizeof(frame));
  TEST_ASSERT_FALSE(openFrame(&gcmB, frame, n, hOut, out));
}

void test_truncated_frame_rejected() {
  Packet in = samplePacket(), out;
  FrameHeader h = sampleHeader(), hOut;
  uint8_t frame[kMaxFrame];
  size_t n = sealFrame(&gcmA, h, in, frame, sizeof(frame));
  TEST_ASSERT_FALSE(openFrame(&gcmA, frame, n - 1, hOut, out));
}

// ------------------------------------------------------------------ anti-replay

void test_replay_rejected() {
  ReplayWindow w;
  TEST_ASSERT_TRUE(w.check(5, 10));
  w.commit(5, 10);
  TEST_ASSERT_FALSE(w.check(5, 10));   // exact replay
  TEST_ASSERT_TRUE(w.check(5, 11));    // next frame
}

void test_replay_out_of_order_window() {
  ReplayWindow w;
  w.commit(5, 100);
  TEST_ASSERT_TRUE(w.check(5, 95));    // late but inside the window, never seen
  w.commit(5, 95);
  TEST_ASSERT_FALSE(w.check(5, 95));   // now seen
  TEST_ASSERT_FALSE(w.check(5, 30));   // too old
  w.commit(5, 200);                    // big jump clears the window
  TEST_ASSERT_FALSE(w.check(5, 100));
  TEST_ASSERT_TRUE(w.check(5, 199));
}

void test_replay_older_boot_rejected() {
  ReplayWindow w;
  w.commit(8, 3);
  TEST_ASSERT_FALSE(w.check(7, 999));  // recorded before the sender rebooted
  TEST_ASSERT_TRUE(w.check(9, 1));     // sender rebooted again: new session
  w.commit(9, 1);
  TEST_ASSERT_FALSE(w.check(8, 4));
}

void test_dedupe_window() {
  DedupeWindow<4> d(1000);
  TEST_ASSERT_FALSE(d.seen(2, 10, 0));
  TEST_ASSERT_TRUE(d.seen(2, 10, 500));
  TEST_ASSERT_FALSE(d.seen(3, 10, 500));
  TEST_ASSERT_FALSE(d.seen(2, 10, 2000));
}

// ---------------------------------------------------------------- voice
void test_voice_chunk_size_whole_frames() {
  TEST_ASSERT_EQUAL(160, gw::voiceChunkBytes(0, gw::kMaxPayload));   // 3200: 8-byte frames
  TEST_ASSERT_EQUAL(156, gw::voiceChunkBytes(8, gw::kMaxPayload));   // 700C: 4-byte frames
  TEST_ASSERT_EQUAL(154, gw::voiceChunkBytes(4, gw::kMaxPayload));   // 1300: 7-byte frames
  TEST_ASSERT_EQUAL(0, gw::voiceChunkBytes(99, gw::kMaxPayload));    // unknown mode
  TEST_ASSERT_EQUAL(0, gw::voiceChunkBytes(0, 2));
}

static gw::VoiceAssembly va;  // 6.4 KB: keep it off the test task's stack

void test_voice_assembly_out_of_order() {
  const size_t cb = gw::voiceChunkBytes(0, gw::kMaxPayload);
  uint8_t chunk[160];
  va.reset(2, 77, 0, cb);
  // three chunks: 160 + 160 + 40 bytes = 45 frames of 8 bytes, delivered 2, 0, 1
  for (int seq : {2, 0, 1}) {
    size_t n = seq == 2 ? 40 : cb;
    memset(chunk, 0x10 + seq, n);
    TEST_ASSERT_TRUE(va.add((uint8_t)seq, 0, chunk, n));
  }
  TEST_ASSERT_TRUE(va.complete(3, 45));
  TEST_ASSERT_EQUAL(360, va.size());
  TEST_ASSERT_EQUAL_HEX8(0x10, va.data()[0]);
  TEST_ASSERT_EQUAL_HEX8(0x11, va.data()[160]);
  TEST_ASSERT_EQUAL_HEX8(0x12, va.data()[359]);
}

void test_voice_assembly_reports_missing() {
  const size_t cb = gw::voiceChunkBytes(8, gw::kMaxPayload);
  uint8_t chunk[160] = {};
  va.reset(2, 78, 8, cb);
  TEST_ASSERT_TRUE(va.add(0, 8, chunk, cb));
  TEST_ASSERT_TRUE(va.add(2, 8, chunk, cb));
  TEST_ASSERT_FALSE(va.complete(3, 117));  // chunk 1 missing
  uint8_t map[16];
  TEST_ASSERT_EQUAL(1, va.bitmap(map, 3));
  TEST_ASSERT_EQUAL_HEX8(0x05, map[0]);    // chunks 0 and 2
  TEST_ASSERT_FALSE(va.add(1, 0, chunk, cb));            // wrong codec mode
  TEST_ASSERT_FALSE(va.add(200, 8, chunk, cb));          // out of range
  TEST_ASSERT_FALSE(va.add(1, 8, chunk, cb + 1));        // larger than a chunk
  TEST_ASSERT_TRUE(va.add(1, 8, chunk, cb));
  TEST_ASSERT_TRUE(va.complete(3, 117));
  TEST_ASSERT_TRUE(va.matches(2, 78));
  TEST_ASSERT_FALSE(va.matches(3, 78));
}

void test_voice_frame_count_cannot_overflow() {
  const size_t cb = gw::voiceChunkBytes(0, gw::kMaxPayload);
  uint8_t chunk[160] = {};
  va.reset(2, 79, 0, cb);
  TEST_ASSERT_TRUE(va.add(0, 0, chunk, cb));
  TEST_ASSERT_FALSE(va.complete(1, 500));  // claims more frames than were sent
}

void setup() {
  delay(2000);  // let the serial monitor attach
  setKey(&gcmA, 0xA5);
  setKey(&gcmB, 0x5A);
  UNITY_BEGIN();
  RUN_TEST(test_header_roundtrip);
  RUN_TEST(test_header_rejects_garbage);
  RUN_TEST(test_nonce_unique_per_counter_and_sender);
  RUN_TEST(test_max_payload_fits_espnow);
  RUN_TEST(test_seal_open_roundtrip);
  RUN_TEST(test_ciphertext_hides_plaintext);
  RUN_TEST(test_tampered_body_rejected);
  RUN_TEST(test_tampered_header_rejected);
  RUN_TEST(test_tampered_tag_rejected);
  RUN_TEST(test_wrong_key_rejected);
  RUN_TEST(test_truncated_frame_rejected);
  RUN_TEST(test_replay_rejected);
  RUN_TEST(test_replay_out_of_order_window);
  RUN_TEST(test_replay_older_boot_rejected);
  RUN_TEST(test_dedupe_window);
  RUN_TEST(test_voice_chunk_size_whole_frames);
  RUN_TEST(test_voice_assembly_out_of_order);
  RUN_TEST(test_voice_assembly_reports_missing);
  RUN_TEST(test_voice_frame_count_cannot_overflow);
  UNITY_END();
}

void loop() {}
