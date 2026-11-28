# Groundwave protocols

## 1. Radio packets (node ↔ node)

### ESP-NOW frame

Broadcast to `FF:FF:FF:FF:FF:FF` on the configured Wi-Fi channel. Defined in [`protocol.h`](../firmware/Groundwave/protocol.h).

| Byte | Field | Notes |
|---|---|---|
| 0–1 | magic | `'G' 'W'` |
| 2 | version | `3` |
| 3 | network id | packets from other networks are ignored |
| 4 | from | sender address (1–254) |
| 5 | to | receiver address, `0xFF` = everyone |
| 6 | type | see below |
| 7–8 | id | little endian |
| 9… | payload | up to 241 bytes (chat text is limited to 200) |

| Type | Name | id | Payload | Reply |
|---|---|---|---|---|
| 1 | Data | message id | UTF-8 text | Ack (always, even for duplicates) |
| 2 | Ack | id of the Data being confirmed | – | – |
| 3 | Hello | 0 | sender's display name | – |
| 4 | Ping | range-test sequence | – | Pong |
| 5 | Pong | sequence from Ping | – | – |
| 6 | Typing | `1` typing, `0` stopped | – | – (refreshed every 1.5 s while typing; receiver clears it after 4 s) |
| 7 | Seen | wire id of the newest incoming message shown on a phone | – | – |

The Hello payload is `<name>` or `<name>\x1F<4 hex digits>`, carrying the latest Seen id. A lost Seen packet is repaired by the next beacon, so "seen" ticks are eventually consistent.

Receivers drop a packet if any of these is true: wrong magic or version, different network id, `from` is not the configured peer, or `to` is neither this node nor broadcast. Data packets are de-duplicated on (from, id) for 60 seconds.

### LoRa frame

The RYLR998 handles addressing (`AT+ADDRESS`) and network filtering (`AT+NETWORKID`) itself, so only an ASCII frame is sent:

```
AT+SEND=<to>,<len>,<type digit><id as 4 hex digits><payload>
e.g. AT+SEND=2,7,1002AHi        (Data, id 0x002A, "Hi")
```

Newlines in the payload are sent as `0x1E` and restored on receive. Broadcast uses address `0`.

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
| `rt_start` | `interval` (ms) | Start the range test |
| `rt_stop` | – | Stop the range test |
| `get_settings` | – | Request the current settings |
| `save_settings` | `name addr peer net ch ssid pass openNetwork sound` | Validate, store, restart. An empty `pass` keeps the current password |
| `reboot` | – | Restart the node |

### Node → phone

| `t` | Fields | When |
|---|---|---|
| `init` | `fw transport freq maxText node{name addr peer net ssid}` | Right after connecting |
| `history` | `first done msgs[]` | After `init`, in chunks of 10 |
| `msg` | `m` (message), optional `ref` | A message was created or changed state |
| `status` | `peer{online typing name ago rssi snr} uptime heap pending rt clients` | Every 2 s and on peer change |
| `cleared` | – | History was cleared |
| `rt` | `ev` (`sent`/`result`/`timeout`) `seq rssi snr rtt` | Range-test events |
| `settings` | `name addr peer net ch ssid hasPass sound transport` | Reply to `get_settings` |
| `settings_saved` | `ssid` | Settings stored, node restarts in 1.5 s |
| `settings_error` | `msg` | Validation failed |
| `error` | `msg`, optional `ref` | e.g. outbox full |

### Message object

```json
{ "id": 52359415, "out": true, "st": "delivered", "text": "Hi", "ts": 1795857515272, "rssi": -48, "snr": 40 }
```

`st` is one of `queued`, `sending`, `delivered`, `seen`, `failed` or `received`. `ts` is epoch ms, or `0` if no phone has given the node the time yet. `rssi` and `snr` appear on incoming messages only.
