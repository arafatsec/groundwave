#include "messenger.h"
#include <esp_random.h>
#include <esp_timer.h>
#include "config.h"
#include "indicator.h"
#include "protocol.h"
#include "secure.h"
#include "settings.h"
#include "transport.h"
#include <freertos/semphr.h>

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

// ---- voice (push-to-talk)
// Largest payload one frame can carry on this radio (legacy RYLR998 frames are base64).
constexpr size_t kPayloadLimit = TRANSPORT == TRANSPORT_LORA ? 143 : gw::kMaxPayload;

// Finished clips live in a small pool on the heap, so history entries stay small.
struct VoiceSlot {
  uint32_t msgId = 0;
  uint8_t mode = 0;
  uint16_t size = 0;
  uint8_t* data = nullptr;
};
constexpr size_t kVoiceSlots = 8;
VoiceSlot slots[kVoiceSlots];
SemaphoreHandle_t slotLock = nullptr;

// Clip being recorded right now (sender side)
bool recActive = false;
uint32_t recMsgId = 0;
uint8_t recMode = 0;
size_t recChunkBytes = 0;
size_t recLen = 0;
uint8_t recSentLive = 0;   // chunks already sent while the button was held
bool recLive = false;
uint8_t* recBuf = nullptr;

// Outgoing clip transfer: chunks waiting for room in the radio queue, then VoiceEnd
struct VoiceTx {
  uint32_t msgId = 0;
  uint8_t pending[gw::kVoiceMaxChunks / 8] = {};
  bool endPending = false;
} vtx;

// Incoming clip
gw::VoiceAssembly* rx = nullptr;   // 6.4 KB, allocated once
uint8_t rxNextPlay = 0;
bool rxLive = false;
uint16_t lastClipDone = 0;
uint8_t lastClipFrom = 0;
bool lastClipValid = false;

uint64_t uptimeMs() { return (uint64_t)(esp_timer_get_time() / 1000); }

size_t phys(size_t logical) { return (histHead + logical) % HISTORY_SIZE; }

void emit(const ChatMessage& m) {
  if (events.onMessage) events.onMessage(m);
}

void emitPeer() {
  if (events.onPeer) events.onPeer();
}

// ---- clip pool
VoiceSlot* findSlot(uint32_t msgId) {
  for (auto& sl : slots)
    if (sl.data && sl.msgId == msgId) return &sl;
  return nullptr;
}

void releaseSlot(uint32_t msgId) {
  if (!slotLock) return;
  xSemaphoreTake(slotLock, portMAX_DELAY);
  VoiceSlot* sl = findSlot(msgId);
  if (sl) {
    free(sl->data);
    *sl = VoiceSlot();
  }
  xSemaphoreGive(slotLock);
}

// Stores a clip; when the pool is full the oldest clip is dropped (its message
// stays in the chat as "voice message, no longer stored").
bool storeClip(uint32_t msgId, uint8_t mode, const uint8_t* data, size_t len) {
  uint8_t* copy = (uint8_t*)malloc(len);
  if (!copy) return false;
  memcpy(copy, data, len);
  xSemaphoreTake(slotLock, portMAX_DELAY);
  VoiceSlot* target = nullptr;
  for (auto& sl : slots)
    if (!sl.data) target = &sl;
  if (!target) {
    target = &slots[0];
    for (auto& sl : slots)
      if (sl.msgId < target->msgId) target = &sl;  // ids grow: smallest = oldest
    free(target->data);
  }
  target->msgId = msgId;
  target->mode = mode;
  target->size = (uint16_t)len;
  target->data = copy;
  xSemaphoreGive(slotLock);
  return true;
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
    releaseSlot(history[idx].id);
  }
  history[idx] = ChatMessage();
  return history[idx];
}

bool sendBytes(gw::PacketType type, uint8_t to, uint16_t id, const uint8_t* payload, size_t len) {
  gw::Packet p;
  p.type = type;
  p.netId = settings.networkId;
  p.from = settings.nodeAddr;
  p.to = to;
  p.id = id;
  p.setPayload(payload, len);
  uint8_t frame[gw::kMaxFrame];
  size_t n = secureSeal(p, frame, sizeof(frame));
  return n && transportSend(frame, n, to);
}

bool send(gw::PacketType type, uint8_t to, uint16_t id, const String& payload = String()) {
  return sendBytes(type, to, id, (const uint8_t*)payload.c_str(), payload.length());
}

// ---- voice transfer
size_t clipChunks(size_t size, size_t chunkBytes) { return chunkBytes ? (size + chunkBytes - 1) / chunkBytes : 0; }

bool sendChunk(uint16_t wire, uint8_t mode, uint8_t seq, const uint8_t* clip, size_t size, size_t chunkBytes) {
  size_t off = (size_t)seq * chunkBytes;
  if (off >= size) return true;
  size_t n = min(chunkBytes, size - off);
  uint8_t buf[gw::kMaxPayload];
  buf[0] = seq;
  buf[1] = mode;
  memcpy(buf + gw::kVoiceChunkHeader, clip + off, n);
  return sendBytes(gw::PacketType::VoiceChunk, settings.peerAddr, wire, buf, gw::kVoiceChunkHeader + n);
}

// Hands queued chunks (then VoiceEnd) to the radio as fast as it accepts them.
void pumpVoiceTx() {
  if (!vtx.msgId) return;
  ChatMessage* m = nullptr;
  for (size_t i = 0; i < histCount; i++)
    if (history[phys(i)].id == vtx.msgId) m = &history[phys(i)];
  if (!m) {
    vtx = VoiceTx();
    return;
  }
  xSemaphoreTake(slotLock, portMAX_DELAY);
  VoiceSlot* sl = findSlot(vtx.msgId);
  if (!sl) {
    xSemaphoreGive(slotLock);
    vtx = VoiceTx();
    return;
  }
  size_t cb = gw::voiceChunkBytes(sl->mode, kPayloadLimit);
  size_t chunks = clipChunks(sl->size, cb);
  int budget = 12;  // frames per loop pass: keeps the web server responsive
  for (size_t seq = 0; seq < chunks && budget > 0; seq++) {
    if (!(vtx.pending[seq / 8] & (1 << (seq % 8)))) continue;
    if (!sendChunk(m->wireId, sl->mode, (uint8_t)seq, sl->data, sl->size, cb)) break;  // radio queue full
    vtx.pending[seq / 8] &= ~(1 << (seq % 8));
    budget--;
  }
  bool chunksLeft = false;
  for (auto b : vtx.pending) chunksLeft |= b != 0;
  if (!chunksLeft && vtx.endPending) {
    uint8_t end[4] = {(uint8_t)chunks, sl->mode, (uint8_t)(m->voiceFrames & 0xFF), (uint8_t)(m->voiceFrames >> 8)};
    if (sendBytes(gw::PacketType::VoiceEnd, settings.peerAddr, m->wireId, end, sizeof(end))) {
      vtx.endPending = false;
      m->lastTryAt = millis();  // the ACK timeout starts once VoiceEnd is out
      m->lastTryUs = micros();
    }
  }
  xSemaphoreGive(slotLock);
}

// Queues chunks for sending: all of them, the ones not yet sent live, or those a NACK asked for.
void queueVoice(ChatMessage& m, const uint8_t* missingMap, bool skipLive) {
  xSemaphoreTake(slotLock, portMAX_DELAY);
  VoiceSlot* sl = findSlot(m.id);
  size_t chunks = sl ? clipChunks(sl->size, gw::voiceChunkBytes(sl->mode, kPayloadLimit)) : 0;
  xSemaphoreGive(slotLock);
  if (!sl) {
    m.state = MsgState::Failed;  // clip no longer stored
    if (inflight >= 0 && history[inflight].id == m.id) inflight = -1;
    emit(m);
    return;
  }
  vtx = VoiceTx();
  vtx.msgId = m.id;
  for (size_t seq = 0; seq < chunks; seq++) {
    bool need = missingMap ? !(missingMap[seq / 8] & (1 << (seq % 8))) : !(skipLive && seq < recSentLive);
    if (need) vtx.pending[seq / 8] |= 1 << (seq % 8);
  }
  vtx.endPending = true;
  pumpVoiceTx();
}

void finishIncomingClip(uint8_t from, int rssi, int snr) {
  ChatMessage& m = addMessage();
  m.id = nextId++;
  m.wireId = rx->clip();
  m.outgoing = false;
  m.state = MsgState::Received;
  m.voiceMode = rx->mode();
  m.voiceFrames = rx->frames();
  m.voiceLive = rxLive;
  m.createdMs = uptimeMs();
  m.rssi = rssi;
  m.snr = snr;
  storeClip(m.id, rx->mode(), rx->data(), rx->size());
  if (rxLive && events.onVoiceLive) events.onVoiceLive(rx->mode(), nullptr, 0, false, true);
  lastClipDone = rx->clip();
  lastClipFrom = from;
  lastClipValid = true;
  rx->clear();
  rxLive = false;
  emit(m);
  indicatorSignal(Signal::MessageIn);
}

void transmit(ChatMessage& m) {
  m.attempts++;
  m.lastTryAt = millis();
  m.lastTryUs = micros();
  if (m.isVoice()) {
    // first attempt: every chunk not already sent live; retries: VoiceEnd only
    // (the receiver answers with a NACK bitmap if anything is missing)
    if (m.attempts == 1) {
      queueVoice(m, nullptr, m.id == recMsgId && recLive);
    } else {
      vtx = VoiceTx();
      vtx.msgId = m.id;
      vtx.endPending = true;
      pumpVoiceTx();
    }
    return;
  }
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

    case gw::PacketType::VoiceChunk: {
      if (p.len <= gw::kVoiceChunkHeader || !rx) break;
      uint8_t seq = p.payload[0], mode = p.payload[1];
      if (lastClipValid && lastClipFrom == p.from && lastClipDone == p.id) break;  // late copy of a finished clip
      if (!rx->matches(p.from, p.id)) {
        size_t cb = gw::voiceChunkBytes(mode, kPayloadLimit);
        if (!cb) break;
        rx->reset(p.from, p.id, mode, cb);
        rxNextPlay = 0;
        rxLive = false;
      }
      if (!rx->add(seq, mode, p.payload + gw::kVoiceChunkHeader, p.len - gw::kVoiceChunkHeader)) break;
      // live playback: play chunks in order as they arrive
      while (rx->has(rxNextPlay) && events.onVoiceLive) {
        size_t cb = gw::voiceChunkBytes(mode, kPayloadLimit);
        bool start = !rxLive;
        rxLive = true;
        size_t n = cb;
        if (rxNextPlay == seq) n = p.len - gw::kVoiceChunkHeader;
        events.onVoiceLive(mode, rx->data() + (size_t)rxNextPlay * cb, n, start, false);
        rxNextPlay++;
      }
      break;
    }

    case gw::PacketType::VoiceEnd: {
      if (p.len < 4 || !rx) break;
      uint8_t chunks = p.payload[0], mode = p.payload[1];
      uint16_t frames = (uint16_t)(p.payload[2] | (p.payload[3] << 8));
      if (lastClipValid && lastClipFrom == p.from && lastClipDone == p.id) {
        send(gw::PacketType::Ack, p.from, p.id);  // we have it; our ACK was lost
        break;
      }
      if (!rx->matches(p.from, p.id)) {
        size_t cb = gw::voiceChunkBytes(mode, kPayloadLimit);
        if (!cb) break;
        rx->reset(p.from, p.id, mode, cb);  // nothing arrived yet: ask for everything
        rxNextPlay = 0;
        rxLive = false;
      }
      if (rx->complete(chunks, frames)) {
        send(gw::PacketType::Ack, p.from, p.id);
        finishIncomingClip(p.from, rssi, snr);
      } else {
        uint8_t map[gw::kVoiceMaxChunks / 8];
        size_t n = rx->bitmap(map, chunks);
        sendBytes(gw::PacketType::VoiceNack, p.from, p.id, map, n);
      }
      break;
    }

    case gw::PacketType::VoiceNack:
      if (inflight >= 0 && history[inflight].wireId == p.id && history[inflight].isVoice()) {
        uint8_t map[gw::kVoiceMaxChunks / 8] = {};
        memcpy(map, p.payload, min((size_t)p.len, sizeof(map)));
        queueVoice(history[inflight], map, false);
      }
      break;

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

// On LoRa a frame and its ACK can take seconds on air (SF11): wait long enough.
uint32_t ackTimeoutMs(const ChatMessage& m) {
  size_t len = m.isVoice() ? 8 : m.text.length();
  uint32_t air = 2 * transportAirtimeMs(len + gw::kOverhead) + transportAirtimeMs(gw::kOverhead);
  return max((uint32_t)ACK_TIMEOUT_MS, air + 400);
}

void serviceOutbox() {
  uint32_t now = millis();

  if (inflight >= 0) {
    ChatMessage& m = history[inflight];
    if (transportBusy() || (vtx.msgId == m.id && (vtx.endPending))) {
      m.lastTryAt = now;  // still sending: the timeout runs from when the radio is done
      return;
    }
    if (now - m.lastTryAt < ackTimeoutMs(m)) return;
    if (m.attempts < MAX_ATTEMPTS) {
      transmit(m);
      return;
    }
    // Peer did not answer this round: park it until the peer is heard again.
    // If the peer is already back (it rejoined while this round was running, after
    // wakeQueued() fired), retry soon instead of waiting the full parking time.
    m.state = MsgState::Queued;
    m.waitRetry = true;
    m.nextTryAt = now + (peer.online() ? 2 * ackTimeoutMs(m) : QUEUED_RETRY_MS);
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

uint32_t ChatMessage::voiceMs() const {
  const gw::VoiceModeInfo* vm = gw::voiceMode(voiceMode);
  return vm ? (uint32_t)voiceFrames * vm->frameMs : 0;
}

void messengerBegin(const MessengerEvents& ev) {
  events = ev;
  slotLock = xSemaphoreCreateMutex();
  rx = new gw::VoiceAssembly();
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

  pumpVoiceTx();
  serviceOutbox();
  serviceRangeTest();
}

// ------------------------------------------------------------------ push-to-talk

uint8_t messengerVoiceMode() {
#if TRANSPORT == TRANSPORT_ESPNOW
  return 0;  // 3200 bit/s: best quality, ESP-NOW has room to spare
#elif TRANSPORT == TRANSPORT_SX1262
  static const uint8_t byPreset[] = {8 /*700C: long range*/, 5 /*1200: balanced*/, 4 /*1300: fast, live*/};
  return byPreset[settings.loraPreset < kLoraPresetCount ? settings.loraPreset : 1];
#else
  return 8;  // legacy RYLR998: 700 bit/s voice messages
#endif
}

bool messengerVoiceStart(uint8_t mode) {
  if (recActive || !gw::voiceMode(mode)) return false;
  if (messengerPendingCount() >= OUTBOX_SIZE) return false;
  if (!recBuf) recBuf = (uint8_t*)malloc(gw::kVoiceMaxBytes);
  if (!recBuf) return false;
  recActive = true;
  recMsgId = nextId++;
  recMode = mode;
  recChunkBytes = gw::voiceChunkBytes(mode, kPayloadLimit);
  recLen = 0;
  recSentLive = 0;
  // stream while talking where the link has room: ESP-NOW, or the SX1262 fast preset
#if TRANSPORT == TRANSPORT_ESPNOW
  recLive = peer.online();
#elif TRANSPORT == TRANSPORT_SX1262
  recLive = peer.online() && settings.loraPreset == 2;
#else
  recLive = false;
#endif
  return true;
}

void messengerVoiceFeed(const uint8_t* frames, size_t len) {
  if (!recActive) return;
  size_t room = gw::kVoiceMaxBytes - recLen;
  if (len > room) len = room;
  memcpy(recBuf + recLen, frames, len);
  recLen += len;
  // live: every full chunk goes out at once, unacknowledged
  while (recLive && (size_t)(recSentLive + 1) * recChunkBytes <= recLen && recSentLive < gw::kVoiceMaxChunks) {
    if (!sendChunk((uint16_t)recMsgId, recMode, recSentLive, recBuf, recLen, recChunkBytes)) break;
    recSentLive++;
  }
}

uint32_t messengerVoiceStop() {
  if (!recActive) return 0;
  recActive = false;
  const gw::VoiceModeInfo* vm = gw::voiceMode(recMode);
  uint16_t frames = vm ? (uint16_t)(recLen / vm->frameBytes) : 0;
  if (frames < 5) return 0;  // under 0.2 s: a slip of the button, not a message
  ChatMessage& m = addMessage();
  m.id = recMsgId;
  m.wireId = (uint16_t)recMsgId;
  m.outgoing = true;
  m.state = MsgState::Queued;
  m.voiceMode = recMode;
  m.voiceFrames = frames;
  m.createdMs = uptimeMs();
  if (!storeClip(m.id, recMode, recBuf, (size_t)frames * vm->frameBytes)) {
    m.state = MsgState::Failed;
  }
  emit(m);
  return m.id;
}

bool messengerVoiceActive() { return recActive; }

size_t messengerVoiceCopy(uint32_t msgId, uint8_t* out, size_t max, uint8_t& mode) {
  if (!slotLock) return 0;
  xSemaphoreTake(slotLock, portMAX_DELAY);
  VoiceSlot* sl = findSlot(msgId);
  size_t n = 0;
  if (sl) {
    n = min((size_t)sl->size, max);
    memcpy(out, sl->data, n);
    mode = sl->mode;
  }
  xSemaphoreGive(slotLock);
  return n;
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
  for (size_t i = 0; i < histCount; i++) releaseSlot(history[phys(i)].id);
  vtx = VoiceTx();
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
