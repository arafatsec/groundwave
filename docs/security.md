# Groundwave security

Groundwave has two links to protect:

```
 Phone ──(1) Wi-Fi──▶ Node 1 ◀──(2) radio: ESP-NOW / LoRa──▶ Node 2 ◀──(1) Wi-Fi── Phone
```

## (2) Node ↔ node radio link

Every radio frame is **encrypted and authenticated with AES-256-GCM**. Implementation: [`secure.cpp`](../firmware/Groundwave/secure.cpp), [`frame_crypto.h`](../firmware/Groundwave/frame_crypto.h), [`protocol.h`](../firmware/Groundwave/protocol.h).

| Attack | Defence |
|---|---|
| **Eavesdropping.** Someone records the radio traffic. | Message text, names, ACKs, typing and seen signals are all encrypted. Only the 18-byte routing header is visible: network id, addresses, counters. |
| **Forgery / man-in-the-middle.** Someone injects or modifies frames. | The 16-byte GCM tag covers the header and the body. Without the network key nobody can produce a valid frame, and changing one bit invalidates it. Rejected frames are counted and shown in the UI (*Link diagnostics → Rejected frames*). |
| **Replay.** Someone re-sends recorded frames. | Each sender stamps frames with its **boot counter** (stored in flash, only increases) and a **frame counter** (+1 per frame). The receiver accepts each (boot, counter) once, within a 64-frame window, and refuses anything from an earlier boot. |
| **Replay after the receiver reboots** (when its window is empty). | Every frame also carries the **receiver's** boot counter as last seen by the sender. Frames recorded before the receiver rebooted carry an old value and are refused. Only presence beacons are exempt, because that's how a sender learns the new boot counter, and replaying an old beacon can't inject messages. |
| **Nonce reuse.** | The nonce is (sender, receiver, boot, counter), never repeated for a key. The boot counter lives in its own flash namespace, so even a factory reset doesn't rewind it. |
| **Brute-forcing a weak key.** | The 256-bit AES key is derived with PBKDF2-HMAC-SHA256 (4096 iterations, salted with the network id). Use the UI's **Generate** button: 20 random characters, about 100 bits. |

**Setting the key.** Open ⚙ → *Radio encryption* on node 1, tap **Generate**, and copy the key. Enter the same key on node 2, then save both. Until you do, the UI shows a yellow **INSECURE** warning, because the factory key (`groundwave-default-key`) is public. You can also use `/key <secret>` over USB.

## (1) Phone ↔ node Wi-Fi link

| Attack | Defence |
|---|---|
| **Sniffing the Wi-Fi.** | The hotspot runs **WPA2/WPA3 transition mode**. Phones with WPA3 use SAE, which gives forward secrecy: recorded traffic stays private **even from someone who knows the password**. Older phones fall back to WPA2-PSK. |
| **Deauthentication / disassociation attacks.** | **Protected Management Frames (802.11w)** are enabled, for WPA3 clients and for WPA2 clients that support it. |
| **Strangers joining your node.** | The Wi-Fi password is the access control: anyone on the hotspot can use the chat. Change it from the default `groundwave` (the UI warns until you do). Use 12 or more random characters. |

## Known limits (be honest about these)

- **The web page is plain HTTP** inside the Wi-Fi. A self-signed HTTPS certificate on the ESP32 would make every phone show a full-screen security warning, so the Wi-Fi encryption above protects this hop instead. Anyone **who knows the Wi-Fi password and joins the hotspot** can read the chat. Treat the Wi-Fi password like a room key.
- **Metadata is visible on the radio:** that two Groundwave nodes are talking, when, how often, and how big each packet is (not what it says).
- **Physical access:** the network key and Wi-Fi password are stored in the ESP32's flash. Someone who steals a node can read them. For high-risk use, enable ESP32 **flash encryption and secure boot** (Espressif's eFuse-based features; irreversible, so read Espressif's documentation first). After a node is lost, set a new key on the remaining one.
- **No per-user identity:** both nodes share one key, so anyone who has it can talk as either node. That fits a two-person link; groups would need per-device keys.
- **Radio jamming** can't be prevented by cryptography. Store-and-forward delivers held messages once the link is back.

## Reporting a problem

If you find a security issue, please open a private report on the repository instead of a public issue.
