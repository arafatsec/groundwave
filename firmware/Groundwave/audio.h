// Push-to-talk audio: INMP441 I2S microphone, MAX98357A I2S amplifier and
// speaker, Codec2 speech compression. Runs in its own FreeRTOS task; every
// function here is called from the loop() task.
#pragma once
#include <Arduino.h>

bool audioBegin();                 // starts I2S and the audio task (idempotent)
bool audioReady();

// Recording (hold-to-talk). Encoded Codec2 frames are collected with audioReadEncoded().
bool     audioStartTalk(uint8_t codecMode);
void     audioStopTalk();
bool     audioTalking();
size_t   audioReadEncoded(uint8_t* out, size_t max);
uint16_t audioFramesRecorded();

// Playback of Codec2 frames: live (begin, feed..., end) or a whole clip.
void audioPlayBegin(uint8_t codecMode);
bool audioPlayFeed(const uint8_t* data, size_t len);
void audioPlayEnd();
void audioPlayClip(uint8_t codecMode, const uint8_t* data, size_t len);
bool audioPlaying();

void audioTone(uint16_t hz, uint16_t ms);  // status sounds through the speaker

// Decodes Codec2 to 8 kHz 16-bit PCM (for the web player). Thread-safe, own state.
struct CODEC2;
struct AudioDecoder {
  CODEC2* c2 = nullptr;
  int samples = 0;
  int bytes = 0;
  bool open(uint8_t codecMode);
  void close();
  ~AudioDecoder() { close(); }
};
