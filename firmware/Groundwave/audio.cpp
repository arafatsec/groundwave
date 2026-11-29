#include "audio.h"
#include "config.h"

extern "C" {
#include <codec2.h>

// Codec2's embedded build (__EMBEDDED__) leaves its allocator to the platform.
void* codec2_malloc(size_t size) { return malloc(size); }
void* codec2_calloc(size_t n, size_t size) { return calloc(n, size); }
void codec2_free(void* p) { free(p); }
}

bool AudioDecoder::open(uint8_t mode) {
  close();
  c2 = codec2_create(mode);
  if (!c2) return false;
  samples = codec2_samples_per_frame(c2);
  bytes = codec2_bytes_per_frame(c2);
  return true;
}

void AudioDecoder::close() {
  if (c2) codec2_destroy(c2);
  c2 = nullptr;
}

#if HAS_AUDIO
#include <ESP_I2S.h>
#include <freertos/stream_buffer.h>

namespace {

// The I2S bus runs at 16 kHz (the INMP441's comfortable range); Codec2 works at
// 8 kHz, so the task decimates on the way in and interpolates on the way out.
constexpr uint32_t kI2sRate = 16000;
constexpr size_t kMaxFrameSamples = 320;  // 40 ms at 8 kHz
constexpr int kMicShift = 13;             // INMP441 24-bit data -> 16-bit with ~8 dB of gain

enum class Cmd : uint8_t { Talk, StopTalk, Play, PlayEnd, Tone };
struct Command {
  Cmd cmd;
  uint8_t mode;
  uint16_t hz;
  uint16_t ms;
};

I2SClass i2s;
TaskHandle_t task = nullptr;
QueueHandle_t cmds = nullptr;
StreamBufferHandle_t encOut = nullptr;  // task -> loop: encoded frames while talking
StreamBufferHandle_t decIn = nullptr;   // loop -> task: frames to play
volatile bool talking = false, playing = false, stopTalk = false, playEnd = false;
volatile uint16_t framesRecorded = 0;
uint8_t playMode = 0;

AudioDecoder enc;  // the encoder reuses the same holder (codec2 state is symmetric)
AudioDecoder dec;

void writeMono16(const int16_t* s8k, int n) {
  // 8 kHz -> 16 kHz by linear interpolation, 32-bit I2S slots
  static int16_t prev = 0;
  int32_t out[2 * kMaxFrameSamples];
  for (int i = 0; i < n; i++) {
    int32_t a = prev, b = s8k[i];
    out[2 * i] = ((a + b) / 2) << 16;
    out[2 * i + 1] = b << 16;
    prev = s8k[i];
  }
  i2s.write((uint8_t*)out, (size_t)n * 2 * sizeof(int32_t));
}

void silence(int ms) {
  int16_t z[kMaxFrameSamples] = {};
  for (int t = 0; t < ms; t += 40) writeMono16(z, 320);
}

void doTone(uint16_t hz, uint16_t ms) {
  int16_t buf[kMaxFrameSamples];
  float phase = 0, step = 2.0f * PI * hz / 8000.0f;
  int total = ms * 8;
  for (int done = 0; done < total; done += kMaxFrameSamples) {
    int n = min((int)kMaxFrameSamples, total - done);
    for (int i = 0; i < n; i++) {
      float env = min(1.0f, min((done + i) / 80.0f, (total - done - i) / 80.0f));  // 10 ms fade
      buf[i] = (int16_t)(sinf(phase) * 9000.0f * env);
      phase += step;
    }
    writeMono16(buf, n);
  }
}

void doTalk(uint8_t mode) {
  if (!enc.open(mode)) return;
  int n = enc.samples;
  int32_t raw[2 * kMaxFrameSamples];
  int16_t pcm[kMaxFrameSamples];
  uint8_t bits[16];
  int32_t dc = 0;
  framesRecorded = 0;
  uint32_t start = millis();
  i2s.readBytes((char*)raw, sizeof(raw));  // discard the button click
  while (!stopTalk && millis() - start < VOICE_MAX_MS) {
    size_t got = i2s.readBytes((char*)raw, (size_t)n * 2 * sizeof(int32_t));
    if (got < (size_t)n * 2 * sizeof(int32_t)) continue;
    for (int i = 0; i < n; i++) {
      // 16 kHz -> 8 kHz: average sample pairs (a simple low-pass), remove DC
      int32_t s = ((raw[2 * i] >> kMicShift) + (raw[2 * i + 1] >> kMicShift)) / 2;
      dc += (s - dc) >> 6;
      s -= dc;
      pcm[i] = (int16_t)constrain(s, -32767, 32767);
    }
    codec2_encode(enc.c2, bits, pcm);
    xStreamBufferSend(encOut, bits, enc.bytes, pdMS_TO_TICKS(50));
    framesRecorded++;
  }
  enc.close();
}

void doPlay(uint8_t mode) {
  if (!dec.open(mode)) return;
  uint8_t bits[16];
  int16_t pcm[kMaxFrameSamples];
  uint32_t lastData = millis();
  silence(40);
  for (;;) {
    size_t got = xStreamBufferReceive(decIn, bits, dec.bytes, pdMS_TO_TICKS(40));
    if (got == (size_t)dec.bytes) {
      codec2_decode(dec.c2, pcm, bits);
      writeMono16(pcm, dec.samples);
      lastData = millis();
      continue;
    }
    // nothing waiting: the clip ended, or live audio is late (allow 1.5 s)
    if ((playEnd && xStreamBufferIsEmpty(decIn)) || millis() - lastData > 1500) break;
  }
  silence(80);
  dec.close();
}

void audioTask(void*) {
  Command c;
  for (;;) {
    if (xQueueReceive(cmds, &c, portMAX_DELAY) != pdTRUE) continue;
    switch (c.cmd) {
      case Cmd::Talk:
        stopTalk = false;
        talking = true;
        doTalk(c.mode);
        talking = false;
        break;
      case Cmd::Play:
        playing = true;
        doPlay(c.mode);
        playing = false;
        playEnd = false;
        break;
      case Cmd::Tone:
        if (!talking) doTone(c.hz, c.ms);
        break;
      default:
        break;
    }
  }
}

}  // namespace

bool audioBegin() {
  if (task) return true;
  i2s.setPins(PIN_I2S_BCLK, PIN_I2S_WS, PIN_I2S_AMP, PIN_I2S_MIC);
  if (!i2s.begin(I2S_MODE_STD, kI2sRate, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT)) {
    Serial.println("[AUDIO] I2S start failed");
    return false;
  }
  cmds = xQueueCreate(8, sizeof(Command));
  encOut = xStreamBufferCreate(2048, 1);
  decIn = xStreamBufferCreate(8192, 1);
  // Codec2 needs a deep stack (FFT work buffers)
  xTaskCreatePinnedToCore(audioTask, "audio", 24576, nullptr, 4, &task, 0);
  Serial.println("[AUDIO] push-to-talk ready");
  return task != nullptr;
}

bool audioReady() { return task != nullptr; }

bool audioStartTalk(uint8_t mode) {
  if (!task || talking || playing) return false;
  xStreamBufferReset(encOut);
  Command c{Cmd::Talk, mode, 0, 0};
  talking = true;  // set before the task picks it up, so the loop sees it at once
  return xQueueSend(cmds, &c, 0) == pdTRUE;
}

void audioStopTalk() { stopTalk = true; }

bool audioTalking() { return talking || (encOut && !xStreamBufferIsEmpty(encOut)); }

size_t audioReadEncoded(uint8_t* out, size_t max) {
  if (!encOut) return 0;
  return xStreamBufferReceive(encOut, out, max, 0);
}

uint16_t audioFramesRecorded() { return framesRecorded; }

void audioPlayBegin(uint8_t mode) {
  if (!task) return;
  xStreamBufferReset(decIn);
  playEnd = false;
  playMode = mode;
  Command c{Cmd::Play, mode, 0, 0};
  xQueueSend(cmds, &c, 0);
}

bool audioPlayFeed(const uint8_t* data, size_t len) {
  if (!decIn) return false;
  return xStreamBufferSend(decIn, data, len, pdMS_TO_TICKS(20)) == len;
}

void audioPlayEnd() { playEnd = true; }

void audioPlayClip(uint8_t mode, const uint8_t* data, size_t len) {
  if (!task || talking) return;
  audioPlayBegin(mode);
  audioPlayFeed(data, len);
  audioPlayEnd();
}

bool audioPlaying() { return playing; }

void audioTone(uint16_t hz, uint16_t ms) {
  if (!task || hz == 0) return;
  Command c{Cmd::Tone, 0, hz, ms};
  xQueueSend(cmds, &c, 0);
}

#else  // no audio hardware in this build

bool audioBegin() { return false; }
bool audioReady() { return false; }
bool audioStartTalk(uint8_t) { return false; }
void audioStopTalk() {}
bool audioTalking() { return false; }
size_t audioReadEncoded(uint8_t*, size_t) { return 0; }
uint16_t audioFramesRecorded() { return 0; }
void audioPlayBegin(uint8_t) {}
bool audioPlayFeed(const uint8_t*, size_t) { return false; }
void audioPlayEnd() {}
void audioPlayClip(uint8_t, const uint8_t*, size_t) {}
bool audioPlaying() { return false; }
void audioTone(uint16_t, uint16_t) {}

#endif
