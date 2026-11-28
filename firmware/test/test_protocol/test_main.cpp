// Unit tests for the over-the-air protocol. Runs on a connected ESP32:
//   pio test -e node_a
#include <Arduino.h>
#include <unity.h>
#include "../../OfflineMessenger/protocol.h"

using namespace om;

static Packet sample() {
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

void test_roundtrip() {
  Packet in = sample(), out;
  uint8_t buf[kMaxFrame];
  size_t n = encode(in, buf, sizeof(buf));
  TEST_ASSERT_EQUAL(kHeaderSize + in.len, n);
  TEST_ASSERT_TRUE(decode(buf, n, out));
  TEST_ASSERT_EQUAL(in.type, out.type);
  TEST_ASSERT_EQUAL(in.netId, out.netId);
  TEST_ASSERT_EQUAL(in.from, out.from);
  TEST_ASSERT_EQUAL(in.to, out.to);
  TEST_ASSERT_EQUAL_HEX16(0xBEEF, out.id);
  TEST_ASSERT_EQUAL(in.len, out.len);
  TEST_ASSERT_EQUAL_MEMORY(in.payload, out.payload, in.len);
}

void test_header_layout() {
  Packet p = sample();
  uint8_t buf[kMaxFrame];
  encode(p, buf, sizeof(buf));
  TEST_ASSERT_EQUAL('O', buf[0]);
  TEST_ASSERT_EQUAL('M', buf[1]);
  TEST_ASSERT_EQUAL(kProtocolVersion, buf[2]);
  TEST_ASSERT_EQUAL_HEX8(0xEF, buf[7]);  // little endian id
  TEST_ASSERT_EQUAL_HEX8(0xBE, buf[8]);
}

void test_empty_payload() {
  Packet in, out;
  in.type = PacketType::Ack;
  in.id = 7;
  uint8_t buf[kMaxFrame];
  size_t n = encode(in, buf, sizeof(buf));
  TEST_ASSERT_EQUAL(kHeaderSize, n);
  TEST_ASSERT_TRUE(decode(buf, n, out));
  TEST_ASSERT_EQUAL(0, out.len);
  TEST_ASSERT_EQUAL(PacketType::Ack, out.type);
}

void test_rejects_garbage() {
  Packet p = sample(), out;
  uint8_t buf[kMaxFrame];
  size_t n = encode(p, buf, sizeof(buf));

  TEST_ASSERT_FALSE(decode(buf, kHeaderSize - 1, out));  // too short

  buf[0] = 'X';
  TEST_ASSERT_FALSE(decode(buf, n, out));                // bad magic
  buf[0] = 'O';

  buf[2] = kProtocolVersion + 1;
  TEST_ASSERT_FALSE(decode(buf, n, out));                // other protocol version
  buf[2] = kProtocolVersion;

  buf[6] = 99;
  TEST_ASSERT_FALSE(decode(buf, n, out));                // unknown type
}

void test_typing_and_seen_types() {
  Packet in, out;
  uint8_t buf[kMaxFrame];
  in.type = PacketType::Typing;
  in.id = 1;
  TEST_ASSERT_TRUE(decode(buf, encode(in, buf, sizeof(buf)), out));
  TEST_ASSERT_EQUAL(PacketType::Typing, out.type);
  in.type = PacketType::Seen;
  in.id = 0x1234;
  TEST_ASSERT_TRUE(decode(buf, encode(in, buf, sizeof(buf)), out));
  TEST_ASSERT_EQUAL(PacketType::Seen, out.type);
  TEST_ASSERT_EQUAL_HEX16(0x1234, out.id);
  buf[6] = 8;  // first unassigned type
  TEST_ASSERT_FALSE(decode(buf, kHeaderSize, out));
}

void test_payload_truncated_to_max() {
  Packet p;
  char big[400];
  memset(big, 'a', sizeof(big));
  p.setPayload(big, sizeof(big));
  TEST_ASSERT_EQUAL(kMaxPayload, p.len);
  uint8_t buf[kMaxFrame];
  TEST_ASSERT_EQUAL(kMaxFrame, encode(p, buf, sizeof(buf)));
}

void test_encode_buffer_too_small() {
  Packet p = sample();
  uint8_t buf[8];
  TEST_ASSERT_EQUAL(0, encode(p, buf, sizeof(buf)));
}

void test_dedupe_window() {
  DedupeWindow<4> d(1000);
  TEST_ASSERT_FALSE(d.seen(2, 10, 0));     // first time
  TEST_ASSERT_TRUE(d.seen(2, 10, 500));    // retransmission
  TEST_ASSERT_FALSE(d.seen(3, 10, 500));   // same id, other sender
  TEST_ASSERT_FALSE(d.seen(2, 11, 500));   // other id
  TEST_ASSERT_FALSE(d.seen(2, 10, 2000));  // window expired -> new message
}

void test_dedupe_evicts_oldest() {
  DedupeWindow<2> d(100000);
  d.seen(1, 1, 0);
  d.seen(1, 2, 0);
  d.seen(1, 3, 0);                          // evicts id 1
  TEST_ASSERT_FALSE(d.seen(1, 1, 0));
  TEST_ASSERT_TRUE(d.seen(1, 3, 0));
}

void setup() {
  delay(2000);  // let the serial monitor attach
  UNITY_BEGIN();
  RUN_TEST(test_roundtrip);
  RUN_TEST(test_header_layout);
  RUN_TEST(test_empty_payload);
  RUN_TEST(test_rejects_garbage);
  RUN_TEST(test_typing_and_seen_types);
  RUN_TEST(test_payload_truncated_to_max);
  RUN_TEST(test_encode_buffer_too_small);
  RUN_TEST(test_dedupe_window);
  RUN_TEST(test_dedupe_evicts_oldest);
  UNITY_END();
}

void loop() {}
