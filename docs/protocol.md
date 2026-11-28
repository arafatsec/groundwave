# Groundwave protocols

## 1. Radio packets (node ↔ node)

### Encrypted frame (protocol v4)

Every frame is AES-256-GCM encrypted. See [security.md](security.md) for the threat model and [`protocol.h`](../firmware/Groundwave/protocol.h) / [`frame_crypto.h`](../firmware/Groundwave/frame_crypto.h) for the code.

```
frame = header (18 B, cleartext, authenticated) | ciphertext(inner) | GCM tag (16 B)
```

| Byte | Header field | Notes |
|---|---|---|
| 0–1 | magic | `'G' 'W'` |
| 2 | version | `4` |
| 3 | network id | frames from other networks are ignored |
| 4 | from | sender address (1–254) |
| 5 | to | receiver address, `0xFF` = everyone |
| 6–9 | boot | sender's boot counter (LE); persisted, only increases |
| 10–13 | counter | sender's frame counter (LE); +1 per frame |
| 14–17 | rx boot | receiver's boot counter as last seen by the sender; binds frames to the receiver's current boot |

| Byte | Inner field (encrypted) | Notes |
|---|---|---|
| 0 | type | see below |
| 1–2 | id | little endian |
| 3… | payload | up to 213 bytes (chat text is limited to 200, or 140 on LoRa) |

Nonce (12 B) = `from | to | boot | counter | 'G' 'W'`. Key = PBKDF2-HMAC-SHA256(network key, `"groundwave/v4/net<id>"`, 4096 iterations).

| Type | Name | id | Payload | Reply |
|---|---|---|---|---|
| 1 | Data | message id | UTF-8 text | Ack (always, even for duplicates) |
| 2 | Ack | id of the Data being confirmed | – | – |
| 3 | Hello | 0 | sender's display name (+ seen id) | – |
| 4 | Ping | range-test sequence | – | Pong |
| 5 | Pong | sequence from Ping | `"<rssi>,<snr>"` as the replying node heard the Ping | – |
| 6 | Typing | `1` typing, `0` stopped | – | – (refreshed every 1.5 s while typing; receiver clears it after 4 s) |
| 7 | Seen | wire id of the newest incoming message shown on a phone | – | – |

The Hello payload is `<name>` or `<name>\x1F<4 hex digits>`, carrying the latest Seen id, so a lost Seen packet is repaired by the next beacon.

**Receive pipeline:**
1. Parse the header and drop anything that isn't for this network, peer and node.
2. Run the replay-window check.
3. Run GCM verify and decrypt.
4. Check that rx boot equals our boot (Hello is exempt).
5. Commit the replay window.
6. Hand the packet to the messenger.

Data packets are additionally de-duplicated on (from, id) for 60 seconds, because retransmissions are new frames.

### LoRa transport

The RYLR998 AT interface is text-only, so each encrypted frame is sent base64-encoded:

```
AT+SEND=<to>,<len>,<base64 frame>
```

The module's 240-character limit allows frames of up to 180 bytes, which is why LoRa messages are limited to 140 bytes. Broadcast uses address `0`.

## 2. WebSocket API (phone ↔ node)

Endpoint: `ws://192.168.4.1/ws`. Every frame is one JSON object with a `t` (type) field.

### Phone → node

| `t` | Fields | Effect |
|---|---|---|
| `hello` | `time` (epoch ms) | Gives the node wall-clock time for timestamps |
| `send` | `ref` (client number), `text` | Queue a message |
| `retry` | `id` | Retry a failed or queued message |
| `typing` | `on` (bool) | This phone's user is (not) typing. Send at most every 1.5 s |
| `seen` | – | This phone is showing the chat; mark the newest incoming message as seen |
| `clear` | – | Delete history on the node, cancelling undelivered messages |
| `rt_start` | `interval` (ms) | Start the two-way link test |
| `rt_stop` | – | Stop the link test |
| `sos` | – | Send an emergency alert (same as the SOS button) |
| `get_settings` | – | Request the current settings |
| `save_settings` | `name addr peer net ch ssid pass openNetwork sound key` | Validate, store, restart. An empty `pass` or `key` keeps the current value |
| `reboot` | – | Restart the node |

### Node → phone

| `t` | Fields | When |
|---|---|---|
| `init` | `fw transport freq maxText node{name addr peer net ssid} sec{cipher defaultKey defaultPass wifi}` | Right after connecting |
| `history` | `first done msgs[]` | After `init`, in chunks of 10 |
| `msg` | `m` (message), optional `ref` | A message was created or changed state |
| `status` | `peer{online typing name ago rssi snr} uptime heap pending rt clients rejected batt_v? batt_pct?` (battery fields only when a cell is connected) | Every 2 s and on peer change |
| `cleared` | – | History was cleared |
| `rt` | `ev` (`sent`/`result`/`timeout`) `seq rssi snr rtt up_rssi up_snr` | Link-test events; `up_*` = how the peer heard our ping |
| `settings` | `name addr peer net ch ssid hasPass sound customKey transport` | Reply to `get_settings` |
| `settings_saved` | `ssid` | Settings stored, node restarts in 1.5 s |
| `settings_error` | `msg` | Validation failed |
| `error` | `msg`, optional `ref` | e.g. outbox full |

### Message object

```json
{ "id": 52359415, "out": true, "st": "delivered", "text": "Hi", "ts": 1795857515272, "rssi": -48, "snr": 40 }
```

`st` is one of `queued`, `sending`, `delivered`, `seen`, `failed` or `received`. Text starting with `🆘 SOS` is an emergency alert; the UI and the receiving node's alarm treat it specially. `ts` is epoch ms, or `0` if no phone has given the node the time yet. `rssi` and `snr` appear on incoming messages only.
