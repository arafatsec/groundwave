#include "messenger.h"
#include <esp_random.h>
#include <esp_timer.h>
#include "config.h"
#include "indicator.h"
#include "protocol.h"
#include "secure.h"
#include "settings.h"
#include "transport.h"

namespace {

MessengerEvents events;

ChatMessage history[HISTORY_SIZE];
size_t histHead = 0;   // physical index of the oldest message
size_t histCount = 0;
int inflight = -1;     // physical index of the message waiting for an ACK
uint32_t nextId = 1;

PeerInfo peer;
bool peerWasOnline = false;
bool peerTypingShown = false;

// typing / seen state we send to the peer
bool typingActive = false;
uint32_t typingSentAt = 0;
bool seenValid = false;
uint16_t lastSeenWire = 0;
uint32_t lastHelloAt = 0;
gw::DedupeWindow<16> dedupe;

bool timeKnown = false;
double epochOffsetMs = 0;

bool rtActive = false;
uint32_t rtInterval = 1000;
uint32_t rtSeq = 0;
bool rtAwaiting = false;
uint32_t rtSentAt = 0;

uint64_t uptimeMs() { return (uint64_t)(esp_timer_get_time() / 1000); }

size_t phys(size_t logical) { return (histHead + logical) % HISTORY_SIZE; }

void emit(const ChatMessage& m) {
  if (events.onMessage) events.onMessage(m);
}

void emitPeer() {
  if (events.onPeer) events.onPeer();
}

ChatMessage& addMessage() {
  size_t idx;
  if (histCount < HISTORY_SIZE) {
    idx = phys(histCount);
    histCount++;
  } else {
    idx = histHead;  // overwrite oldest
    histHead = (histHead + 1) % HISTORY_SIZE;
    if ((int)idx == inflight) inflight = -1;
  }
  history[idx] = ChatMessage();
  return history[idx];
}

void send(gw::PacketType type, uint8_t to, uint16_t id, const String& payload = String()) {
  gw::Packet p;
  p.type = type;
  p.netId = settings.networkId;
  p.from = settings.nodeAddr;
  p.to = to;
  p.id = id;
  p.setPayload(payload.c_str(), payload.length());
  uint8_t frame[gw::kMaxFrame];
  size_t n = secureSeal(p, frame, sizeof(frame));
  if (n) transportSend(frame, n, to);
}

void transmit(ChatMessage& m) {
  m.attempts++;
  m.lastTryAt = millis();
  m.lastTryUs = micros();
  send(gw::PacketType::Data, settings.peerAddr, m.wireId, m.text);
}

void wakeQueued() {
  for (size_t i = 0; i < histCount; i++) {
    ChatMessage& m = history[phys(i)];
    if (m.outgoing && m.state == MsgState::Queued) m.waitRetry = false;
  }
}

void sendHello() {
  String payload = settings.nodeName;
  if (seenValid) {
    char tail[7];
    snprintf(tail, sizeof(tail), "\x1F%04X", lastSeenWire);
    payload += tail;
  }
  send(gw::PacketType::Hello, gw::kBroadcast, 0, payload);
}

// The peer displayed our message with this wire id: it and every earlier
// delivered/in-flight message are now "seen".
void applySeen(uint16_t wire) {
  int found = -1;
  for (size_t i = 0; i < histCount; i++) {
    const ChatMessage& m = history[phys(i)];
    if (m.outgoing && m.wireId == wire) found = (int)i;
  }
  if (found < 0) return;
  for (int i = 0; i <= found; i++) {
    size_t idx = phys(i);
    ChatMessage& m = history[idx];
    if (!m.outgoing || m.state == MsgState::Seen) continue;
    bool sent = m.state == MsgState::Delivered || m.state == MsgState::Sending;
    if (!sent && i != found) continue;  // never-sent or failed earlier messages stay as they are
    if ((int)idx == inflight) inflight = -1;
    m.state = MsgState::Seen;
    emit(m);
  }
}

int hexDigit(uint8_t c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

void onPacket(const gw::Packet& p, int rssi, int snr) {
  if (p.netId != settings.networkId) return;
  if (p.from == settings.nodeAddr || p.from != settings.peerAddr) return;
  if (p.to != settings.nodeAddr && p.to != gw::kBroadcast) return;

  peer.everHeard = true;
  peer.lastHeard = millis();
  peer.rssi = rssi;
  peer.snr = snr;

  switch (p.type) {
    case gw::PacketType::Hello: {
      String name;
      size_t i = 0;
      for (; i < p.len && p.payload[i] != 0x1F && name.length() < MAX_NAME_LEN; i++) name += (char)p.payload[i];
      while (i < p.len && p.payload[i] != 0x1F) i++;
      if (name != peer.name) {
        peer.name = name;
        emitPeer();
      }
      if (i + 5 <= p.len) {  // "\x1F" + 4 hex digits
        int id = 0;
        bool ok = true;
        for (size_t k = i + 1; k < i + 5; k++) {
          int v = hexDigit(p.payload[k]);
          if (v < 0) ok = false;
          id = (id << 4) | (v & 0xF);
        }
        if (ok) applySeen((uint16_t)id);
      }
      break;
    }

    case gw::PacketType::Typing:
      peer.typingUntil = p.id ? (millis() + TYPING_TIMEOUT_MS) | 1 : 0;
      break;

    case gw::PacketType::Seen:
      applySeen(p.id);
      break;

    case gw::PacketType::Ack:
      if (inflight >= 0 && history[inflight].wireId == p.id) {
        ChatMessage& m = history[inflight];
        m.state = MsgState::Delivered;
        inflight = -1;
        emit(m);
        indicatorSignal(Signal::Delivered);
      }
      break;

    case gw::PacketType::Data: {
      peer.typingUntil = 0;  // a message arrived: they stopped typing
      send(gw::PacketType::Ack, p.from, p.id);  // ACK duplicates too: our last ACK may have been lost
      if (dedupe.seen(p.from, p.id, millis())) break;
      ChatMessage& m = addMessage();
      m.id = nextId++;
      m.wireId = p.id;
      m.outgoing = false;
      m.state = MsgState::Received;
      m.text.reserve(p.len);
      for (size_t i = 0; i < p.len; i++) m.text += (char)p.payload[i];
      m.createdMs = uptimeMs();
      m.rssi = rssi;
      m.snr = snr;
      emit(m);
      indicatorSignal(m.text.startsWith(kSosMarker) ? Signal::SosIn : Signal::MessageIn);
      break;
    }

    case gw::PacketType::Ping: {
      // Reply with how we heard the ping, so the sender sees both directions.
      String heard = String(rssi) + "," + String(snr);
      send(gw::PacketType::Pong, p.from, p.id, heard);
      break;
    }

    case gw::PacketType::Pong:
      if (rtActive && rtAwaiting && p.id == (uint16_t)rtSeq) {
        rtAwaiting = false;
        String heard;
        for (size_t i = 0; i < p.len && i < 16; i++) heard += (char)p.payload[i];
        int comma = heard.indexOf(',');
        int upRssi = comma > 0 ? heard.substring(0, comma).toInt() : 0;
        int upSnr = comma > 0 ? heard.substring(comma + 1).toInt() : 0;
        if (events.onRange) events.onRange(RangeEvent::Result, rtSeq, rssi, snr, millis() - rtSentAt, upRssi, upSnr);
        indicatorSignal(Signal::LinkTestOk);
      }
      break;
  }
}

// Every received frame is authenticated and decrypted before the messenger
// sees it; anything forged, tampered or replayed is dropped in secureOpen().
void onFrame(const uint8_t* frame, size_t len, int rssi, int snr) {
  gw::Packet p;
  if (secureOpen(frame, len, p)) onPacket(p, rssi, snr);
}

void serviceOutbox() {
  uint32_t now = millis();

  if (inflight >= 0) {
    ChatMessage& m = history[inflight];
    if (now - m.lastTryAt < ACK_TIMEOUT_MS) return;
    if (m.attempts < MAX_ATTEMPTS) {
      transmit(m);
      return;
    }
    // Peer did not answer this round: park it until the peer is heard again.
    // If the peer is already back (it rejoined while this round was running, after
    // wakeQueued() fired), retry soon instead of waiting the full parking time.
    m.state = MsgState::Queued;
    m.waitRetry = true;
    m.nextTryAt = now + (peer.online() ? 2 * ACK_TIMEOUT_MS : QUEUED_RETRY_MS);
    inflight = -1;
    emit(m);
  }

  for (size_t i = 0; i < histCount; i++) {
    size_t idx = phys(i);
    ChatMessage& m = history[idx];
    if (!m.outgoing || m.state != MsgState::Queued) continue;
    if (uptimeMs() - m.createdMs > MESSAGE_EXPIRY_MS) {
      m.state = MsgState::Failed;
      emit(m);
      indicatorSignal(Signal::Failed);
      continue;
    }
    if (m.waitRetry && (int32_t)(now - m.nextTryAt) < 0) continue;
    m.state = MsgState::Sending;
    m.attempts = 0;
    m.waitRetry = false;
    inflight = (int)idx;
    transmit(m);
    emit(m);
    return;
  }
}

void serviceRangeTest() {
  if (!rtActive) return;
  uint32_t now = millis();
  if (rtAwaiting && now - rtSentAt > RT_TIMEOUT_MS) {
    rtAwaiting = false;
    if (events.onRange) events.onRange(RangeEvent::Timeout, rtSeq, 0, 0, 0, 0, 0);
    indicatorSignal(Signal::LinkTestLost);
  }
  if (!rtAwaiting && now - rtSentAt >= rtInterval) {
    rtSeq++;
    rtAwaiting = true;
    rtSentAt = now;
    send(gw::PacketType::Ping, settings.peerAddr, (uint16_t)rtSeq);
    if (events.onRange) events.onRange(RangeEvent::Sent, rtSeq, 0, 0, 0, 0, 0);
  }
}

}  // namespace

// ------------------------------------------------------------------ PeerInfo

bool PeerInfo::online() const { return everHeard && millis() - lastHeard < PEER_TIMEOUT_MS; }

bool PeerInfo::typing() const { return typingUntil && (int32_t)(millis() - typingUntil) < 0; }

int32_t PeerInfo::agoMs() const { return everHeard ? (int32_t)(millis() - lastHeard) : -1; }

String PeerInfo::displayName() const { return name.length() ? name : "Node " + String(settings.peerAddr); }

// ------------------------------------------------------------------ public API

void messengerBegin(const MessengerEvents& ev) {
  events = ev;
  nextId = (esp_random() & 0x7FFFFFF) + 1;  // random start: wire ids differ after a reboot
  lastHelloAt = millis() - HELLO_INTERVAL_MS; // announce immediately
  transportBegin(onFrame);
}

void messengerLoop() {
  transportPoll();

  uint32_t now = millis();
  if (now - lastHelloAt >= HELLO_INTERVAL_MS) {
    lastHelloAt = now;
    sendHello();
  }

  bool online = peer.online();
  if (online != peerWasOnline) {
    peerWasOnline = online;
    if (online) wakeQueued();  // store-and-forward: deliver what piled up
    emitPeer();
  }

  bool typing = peer.typing();
  if (typing != peerTypingShown) {
    peerTypingShown = typing;
    emitPeer();
  }

  serviceOutbox();
  serviceRangeTest();
}

uint32_t messengerSend(const String& text, String& error) {
  if (text.length() == 0) {
    error = "Message is empty";
    return 0;
  }
  if (text.length() > MAX_TEXT_BYTES) {
    error = "Message is too long";
    return 0;
  }
  if (messengerPendingCount() >= OUTBOX_SIZE) {
    error = "Too many undelivered messages";
    return 0;
  }
  typingActive = false;  // the receiver clears the indicator when the message lands
  ChatMessage& m = addMessage();
  m.id = nextId++;
  m.wireId = (uint16_t)m.id;
  m.outgoing = true;
  m.state = MsgState::Queued;
  m.text = text;
  m.createdMs = uptimeMs();
  emit(m);
  return m.id;
}

bool messengerRetry(uint32_t id) {
  for (size_t i = 0; i < histCount; i++) {
    ChatMessage& m = history[phys(i)];
    if (m.id != id || !m.outgoing) continue;
    if (m.state != MsgState::Failed && m.state != MsgState::Queued) return false;
    m.state = MsgState::Queued;
    m.waitRetry = false;
    m.createdMs = uptimeMs();  // restart expiry
    emit(m);
    return true;
  }
  return false;
}

uint32_t messengerSendSos() {
  String err;
  String text = String(kSosMarker) + ": " + settings.nodeName + " pressed the emergency button";
  uint32_t id = messengerSend(text, err);
  if (id) indicatorSignal(Signal::SosSent);
  return id;
}

void messengerSetTyping(bool typing) {
  uint32_t now = millis();
  if (typing) {
    if (typingActive && now - typingSentAt < TYPING_TX_MIN_MS) return;
    typingActive = true;
    typingSentAt = now;
    send(gw::PacketType::Typing, settings.peerAddr, 1);
  } else if (typingActive) {
    typingActive = false;
    send(gw::PacketType::Typing, settings.peerAddr, 0);
  }
}

void messengerMarkSeen() {
  for (int i = (int)histCount - 1; i >= 0; i--) {
    const ChatMessage& m = history[phys(i)];
    if (m.outgoing) continue;
    if (seenValid && m.wireId == lastSeenWire) return;  // already reported
    seenValid = true;
    lastSeenWire = m.wireId;
    send(gw::PacketType::Seen, settings.peerAddr, lastSeenWire);
    return;
  }
}

void messengerClearHistory() {
  histHead = 0;
  histCount = 0;
  inflight = -1;
  seenValid = false;
  if (events.onCleared) events.onCleared();
}

size_t messengerHistoryCount() { return histCount; }

const ChatMessage& messengerHistoryAt(size_t i) { return history[phys(i)]; }

size_t messengerPendingCount() {
  size_t n = 0;
  for (size_t i = 0; i < histCount; i++) {
    const ChatMessage& m = history[phys(i)];
    if (m.outgoing && (m.state == MsgState::Queued || m.state == MsgState::Sending)) n++;
  }
  return n;
}

const PeerInfo& messengerPeer() { return peer; }

void messengerSetTime(double epochMs) {
  if (epochMs < 1.6e12) return;  // ignore nonsense
  epochOffsetMs = epochMs - (double)uptimeMs();
  timeKnown = true;
}

double messengerEpochMs(const ChatMessage& m) {
  return timeKnown ? epochOffsetMs + (double)m.createdMs : 0;
}

void rangeTestStart(uint32_t intervalMs) {
  rtInterval = constrain(intervalMs, 200UL, 60000UL);
  rtSeq = 0;
  rtAwaiting = false;
  rtSentAt = millis() - rtInterval;
  rtActive = true;
}

void rangeTestStop() {
  rtActive = false;
  rtAwaiting = false;
}

bool rangeTestActive() { return rtActive; }
