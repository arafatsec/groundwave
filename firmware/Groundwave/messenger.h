// Messaging core: outbox with retries and store-and-forward, delivery ACKs,
// duplicate filtering, peer presence, message history and range test.
// Transport-independent; all calls must come from the loop() task.
#pragma once
#include <Arduino.h>

enum class MsgState : uint8_t {
  Queued,     // waiting to be sent (or waiting for the peer to come back)
  Sending,    // on air, waiting for ACK
  Delivered,  // peer confirmed
  Failed,     // gave up (expired); can be retried
  Received,   // incoming
  Seen,       // peer has displayed it (implies delivered)
};

struct ChatMessage {
  uint32_t id = 0;          // local id, unique per boot
  uint16_t wireId = 0;      // id used on air
  bool     outgoing = false;
  MsgState state = MsgState::Queued;
  String   text;
  uint64_t createdMs = 0;   // uptime ms
  int16_t  rssi = 0;
  int16_t  snr = 0;
  // outbox bookkeeping
  uint8_t  attempts = 0;
  uint32_t lastTryAt = 0;
  uint32_t lastTryUs = 0;   // micros() of the last attempt (delivery timing)
  bool     waitRetry = false;
  uint32_t nextTryAt = 0;
  // voice messages (push-to-talk): Codec2 frames kept in the clip pool
  uint8_t  voiceMode = 0;
  uint16_t voiceFrames = 0;   // 0 = text message
  bool     voiceLive = false; // incoming clip was already played while it arrived
  bool isVoice() const { return voiceFrames > 0; }
  uint32_t voiceMs() const;
};

struct PeerInfo {
  bool     everHeard = false;
  uint32_t lastHeard = 0;   // millis()
  int      rssi = 0;
  int      snr = 0;
  String   name;
  uint32_t typingUntil = 0;  // millis(); 0 = not typing
  bool online() const;
  bool typing() const;
  int32_t  agoMs() const;   // -1 if never heard
  String   displayName() const;  // name from HELLO, or "Node <addr>" until heard
};

enum class RangeEvent : uint8_t { Sent, Result, Timeout };

// Messages starting with this marker are emergency alerts (SOS button).
constexpr const char* kSosMarker = "\xF0\x9F\x86\x98 SOS";

struct MessengerEvents {
  void (*onMessage)(const ChatMessage& m) = nullptr;   // created or state changed
  void (*onPeer)() = nullptr;                          // online/offline or name change
  // Link test: rssi/snr = how we heard the reply; upRssi/upSnr = how the peer heard our ping.
  void (*onRange)(RangeEvent ev, uint32_t seq, int rssi, int snr, uint32_t rttMs, int upRssi, int upSnr) = nullptr;
  void (*onCleared)() = nullptr;
  // Live push-to-talk: frames to play as they arrive (start / frames / end).
  void (*onVoiceLive)(uint8_t mode, const uint8_t* frames, size_t len, bool start, bool end) = nullptr;
};

void messengerBegin(const MessengerEvents& events);
void messengerLoop();

// Returns the new message id, or 0 with `error` set.
uint32_t messengerSend(const String& text, String& error);
bool     messengerRetry(uint32_t id);
void     messengerSetTyping(bool typing);   // local user is (not) typing
uint32_t messengerSendSos();                // emergency alert, e.g. from the SOS button
void     messengerMarkSeen();               // a phone is showing the chat: tell the peer
void     messengerClearHistory();

// Push-to-talk. Start when the TALK button goes down, feed the encoded Codec2
// frames while it is held, stop when it is released (sends or queues the clip).
bool     messengerVoiceStart(uint8_t codecMode);
void     messengerVoiceFeed(const uint8_t* frames, size_t len);
uint32_t messengerVoiceStop();
bool     messengerVoiceActive();
uint8_t  messengerVoiceMode();   // Codec2 mode that suits the current radio link
// Copies a stored clip (for the web player / replay). Thread-safe.
size_t   messengerVoiceCopy(uint32_t msgId, uint8_t* out, size_t max, uint8_t& mode);

size_t             messengerHistoryCount();
const ChatMessage& messengerHistoryAt(size_t i);   // 0 = oldest
size_t             messengerPendingCount();
const PeerInfo&    messengerPeer();

// Wall-clock time comes from the phone (the ESP32 has no RTC).
void   messengerSetTime(double epochMs);
double messengerEpochMs(const ChatMessage& m);     // 0 if time unknown

void rangeTestStart(uint32_t intervalMs);
void rangeTestStop();
bool rangeTestActive();
