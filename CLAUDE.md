# Groundwave (ESP32 off-grid messenger, ESP-NOW / RYLR998 LoRa)

Formerly "Offline Messenger" (renamed in v2.3.0).

Two-node text chat with no internet. Each phone joins its node's Wi-Fi AP (Wi-Fi `Groundwave-1`/`-2`, password `groundwave`, http://192.168.4.1). Nodes talk over ESP-NOW (default) or a REYAX RYLR998 LoRa module. Firmware v2.7.0 (on GitHub); see README.md, docs/architecture.md and docs/protocol.md.

## Status (last session: 2026-11-29)
- **v2.5.0 is on GitHub** at github.com/arafatsec/groundwave (public; commits use the user's GitHub noreply email). Both boards run v2.6.0 (v2.6.0 not pushed yet).
- **Verified on the boards:** chat both ways, store-and-forward, delivery/seen receipts, typing, SOS over the radio, AES-256-GCM link (wrong-key test rejected every frame), settings persist across flashes, 15 unit tests pass.
- **v2.6.0 (2026-11-29, local commit):** 1.54" e-paper (GxEPD2_154_D67, own FreeRTOS task, Wi-Fi QR via the core's esp_qrcode), battery on GPIO35, PCB J9, cover with display window + 66x44 solar sticker recess, CN3791 MPPT + 5 V boost. Builds (85% flash); **flashed on both boards and verified** (chat both ways, receipts, SOS, /status with battery "not connected" on USB, no hang with no display attached). No display/panel hardware yet, so the screen itself is untested.
- **v2.6.1 (local, not pushed):** store-and-forward fix (a message mid-retry when the peer returned was parked 15 s; now retries in 0.8 s) and on-device delivery timing in the console. Built, but the boards run the fix flashed under the 2.6.0 label.
- **Research paper draft (local only, gitignored and removed from GitHub; it remains in older commit history):** `paper/` (main.tex, main.pdf, measure.py, figures.py, raw data). Bench: 300/300 delivered, median RTT 6.5-8.3 ms; store-and-forward worst case 16.9 s -> 2.7 s. Plan: arXiv (cs.NI, cross-list cs.CR); alphaXiv picks it up automatically. Author order: Prof. Saha first, Arafat second (user decision 2026-11-30); Saha must approve before submission; arXiv endorsement may be needed. Rebuild: `latexmk -pdf main.tex` in paper/ (MiKTeX auto-installs packages).
- **alphaXiv profile:** alphaxiv.org/@arafat-ul-islam (bio + links done). To do: Experience role, photo, add the paper. "@arafat-islam" is a different person.
- **v2.7.0 (pushed 2026-11-30):** SX1262 (Ai-Thinker Ra-01SH) long-range driver `transport_sx1262.cpp` (RadioLib, presets long/balanced/fast, `/preset`, `/power`), push-to-talk voice (`audio.cpp`, Codec2 LGPL vendored in `firmware/lib/codec2` via `tools/vendor_codec2.py`, `/talk <s>`, `/audio on`, WAV playback at `/voice?id=`), carrier v2 PCB (Ra-01SH + U.FL, J10 cover harness, DRC/ERC clean), cover with speaker grille + mic port, side TALK hole. New pin map in config.h. Builds node_a and sx_a (huge_app partition). Verified on both boards 2026-11-30: 19 unit tests pass, text both ways, /talk voice both ways (live over ESP-NOW) and a voice message held while the peer was offline. Not verified: real mic/speaker/TALK button, the Ra-01SH radio itself (no modules yet; check TXEN/RXEN can stay open).
- **Not verified yet:**
  - The two-way link test and the SOS app button (only in the UI preview).
  - The WS2812 LED, buzzer and SOS button pins (no parts wired yet).
  - Any LoRa hardware (no modules yet).
  - Whether phones connect to the WPA2/WPA3 transition-mode hotspot.
- **Boards are provisioned** with a custom network key and a custom Wi-Fi password. Both are stored in `credentials.local.txt` (gitignored, never commit it). The Wi-Fi defaults below only apply after a factory reset.
- **Credit policy:** SciCraft gets a thank-you only (README, CREDITS.md). LICENSE keeps his MIT line for the pre-2.5 history. Don't reintroduce his files.

## Next steps (agreed roadmap, see the funding proposal)
1. Buy 2 RYLR998 modules (867 MHz) and test LoRa range on campus with `/at` and the link test.
2. Multi-hop mesh relay over LoRa (the biggest feature).
3. GPS module on UART1 (GPIO34/33) so an SOS carries a location.
4. Solar + battery build and power measurements; IP65 enclosure.
5. Group channels and broadcast alerts, a Bangla one-tap UI, then a gateway node.
6. For the university proposal: get supplier quotes and a supervisor; start the BTRC enquiry.

## User's hardware
- **No LoRa modules yet**: only 2 bare ESP32 boards (CH343 USB) on **COM3 = node 1** and **COM4 = node 2**.
- Use the ESP-NOW envs (`node_a` / `node_b`). Node v2 LoRa = `sx_a` / `sx_b` (SX1262); legacy RYLR998 = `lora_a` / `lora_b`. LoRa paths compile but are **untested on hardware**.

## Build / flash / test (from firmware/)
- `pio` is not on PATH; use `python -m platformio …` (installed with pip --user).
- Flash: `python -m platformio run -e node_a -t upload --upload-port COM3` (node_b → COM4).
- Unit tests on the board: `python -m platformio test -e node_a --upload-port COM3 --test-port COM3` (15 protocol/crypto tests).
- UI preview without hardware: `python tools/ui_preview.py` → http://localhost:8765 (simulated node in tools/mock_ws.js).
- Hardware test: open both COM ports with pyserial and type into the USB console (plain text = send). Holding RTS high with DTR low keeps a board in reset, which simulates the peer going offline.

## Design rules
- All messenger/transport state is touched only on the loop() task. WebSocket callbacks push into a mutex-guarded inbox (web.cpp), and the ESP-NOW receive callback pushes into a FreeRTOS queue.
- Settings live in NVS (`settings.cpp`, namespace "gw"; old "om" namespace is migrated once on boot), so one firmware serves both nodes. Build flags only set factory defaults (`DEFAULT_NODE_ADDR` / `DEFAULT_PEER_ADDR`).
- Edit the UI in `firmware/web/`. `web_ui.h` is generated by `tools/build_web_ui.py` (PlatformIO pre-script), so never edit it by hand.
- Keep `protocol.h` header-only and hardware-free so tests can include it.
- ArduinoJson **6.x**. Read numbers with `.as<uint32_t>()`, never `| 0`: that parses as int and turned ids > 2^31 into 0 (a real bug we hit).
- Libraries: ESP32Async/AsyncTCP and ESP32Async/ESPAsyncWebServer (the me-no-dev forks don't build on core 3.x).

## LoRa notes (for when modules arrive)
- Groundwave Node v1 pins (hardware/README.md): LoRa UART2 RX=GPIO16, TX=GPIO17; e-paper CLK 18, DIN 23, CS 26, DC 4, RST 14, BUSY 13; WS2812 LED GPIO27; passive buzzer GPIO25; SOS button GPIO32; GPS reserved GPIO34/33. RYLR998 runs on 3.3 V only; default band 867 MHz (Bangladesh 866-868).
- The module allows one AT+SEND in flight, so transport_lora.cpp queues commands. Frames are the encrypted binary frame, base64-encoded. `/at <cmd>` in the console talks to the module.
- RYLR998 network ID must be 3–15 or 18.
- Since v2.5 no SciCraft files remain in the tree (only in history before 2.5); CREDITS.md thanks SciCraft and LICENSE keeps his notice for that history.
- Sketch lives in `firmware/Groundwave/Groundwave.ino` (folder name must match the .ino for Arduino IDE). Radio magic is `GW`, protocol version 4.
- Security (docs/security.md): AES-256-GCM per frame (frame_crypto.h), key = PBKDF2 of `settings.netKey` (default `groundwave-default-key`). The boot counter is in NVS namespace "gwsec" (never cleared). secureOpen() pipeline: header filter, replay check, GCM open, rxBoot == myBoot (Hello exempt), then commit. Hotspot uses WPA2/WPA3 + PMF. Test a wrong key over USB with `/key <x>` on one board.
