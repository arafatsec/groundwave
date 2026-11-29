// Simulated node for previewing the web UI on a PC (used by ui_preview.py).
// Replaces window.WebSocket with a fake that speaks the same JSON protocol.
(() => {
  const now = Date.now();
  let nextId = 100;
  const settings = { name: "Node 1", addr: 1, peer: 2, net: 18, ch: 1, ssid: "Groundwave-1", hasPass: true, sound: true, customKey: false, transport: "ESP-NOW" };
  const history = [
    { id: nextId++, out: false, st: "received", text: "Hi! Can you read me?", ts: now - 3600e3 * 26, rssi: -48, snr: 40 },
    { id: nextId++, out: true, st: "delivered", text: "Loud and clear 👋", ts: now - 3600e3 * 26 + 60e3 },
    { id: nextId++, out: false, st: "received", text: "Meet at the gate in 10 min?", ts: now - 600e3, rssi: -61, snr: 33 },
    { id: nextId++, out: true, st: "delivered", text: "On my way", ts: now - 540e3 },
    { id: nextId++, out: false, st: "received", text: "", voice: { ms: 4200, av: true }, ts: now - 300e3, rssi: -63, snr: 30 },
    { id: nextId++, out: true, st: "queued", text: "I'm here, where are you?", ts: now - 30e3 },
  ];
  let peerOnline = true;
  let peerTyping = false;
  let rtTimer = null;

  class FakeWS {
    constructor() {
      this.readyState = 0;
      setTimeout(() => {
        this.readyState = 1;
        this.onopen && this.onopen();
        this.emit({ t: "init", fw: "2.5.0", transport: "ESP-NOW", freq: 2412000000, maxText: 200,
          node: { name: settings.name, addr: 1, peer: 2, net: 18, ssid: settings.ssid },
          sec: { cipher: "AES-256-GCM", defaultKey: true, defaultPass: true, wifi: "WPA2/WPA3" } });
        this.emit({ t: "history", first: true, done: true, msgs: history });
        this.status();
        this.timer = setInterval(() => this.status(), 2000);
      }, 400);
    }
    emit(o) { setTimeout(() => this.onmessage && this.onmessage({ data: JSON.stringify(o) }), 30); }
    status() {
      this.emit({ t: "status", peer: { online: peerOnline, typing: peerTyping, name: "Rafi's node", ago: peerOnline ? 800 : 95000, rssi: -58, snr: 35 },
        uptime: 5234, heap: 182000, pending: history.filter((m) => m.st === "queued").length, rt: !!rtTimer, clients: 1, rejected: 3, batt_v: 3.94, batt_pct: 75 });
    }
    send(raw) {
      const m = JSON.parse(raw);
      if (m.t === "send") {
        const msg = { id: nextId++, out: true, st: "queued", text: m.text, ts: Date.now() };
        history.push(msg);
        this.emit({ t: "msg", ref: m.ref >>> 0, m: msg });  // firmware echoes ref as uint32
        setTimeout(() => { msg.st = "sending"; this.emit({ t: "msg", m: msg }); }, 150);
        setTimeout(() => {
          msg.st = m.text.toLowerCase().includes("fail") ? "failed" : "delivered";
          this.emit({ t: "msg", m: msg });
          if (msg.st === "delivered") {
            // the other side reads it, types for a bit, then answers
            setTimeout(() => { msg.st = "seen"; this.emit({ t: "msg", m: msg }); }, 700);
            setTimeout(() => { peerTyping = true; this.status(); }, 1000);
            setTimeout(() => {
              peerTyping = false;
              this.status();
              this.emit({ t: "msg", m: { id: nextId++, out: false, st: "received", text: "Got it: " + m.text, ts: Date.now(), rssi: -57, snr: 34 } });
            }, 3800);
          }
        }, 500);
      } else if (m.t === "sos") {
        const msg = { id: nextId++, out: true, st: "queued", text: "\u{1F198} SOS: Node 1 pressed the emergency button", ts: Date.now() };
        history.push(msg);
        this.emit({ t: "msg", m: msg });
        setTimeout(() => { msg.st = "delivered"; this.emit({ t: "msg", m: msg }); }, 500);
      } else if (m.t === "retry") {
        const msg = history.find((h) => h.id === m.id);
        if (msg) { msg.st = "delivered"; this.emit({ t: "msg", m: msg }); }
      } else if (m.t === "get_settings") {
        this.emit({ t: "settings", ...settings });
      } else if (m.t === "save_settings") {
        if (m.addr === m.peer) return this.emit({ t: "settings_error", msg: "This node and the other node need different addresses" });
        this.emit({ t: "settings_saved", ssid: m.ssid });
      } else if (m.t === "clear") {
        history.length = 0;
        this.emit({ t: "cleared" });
      } else if (m.t === "rt_start") {
        let seq = 0;
        rtTimer = setInterval(() => {
          seq++;
          this.emit({ t: "rt", ev: "sent", seq });
          if (Math.random() < 0.1) setTimeout(() => this.emit({ t: "rt", ev: "timeout", seq }), 300);
          else this.emit({ t: "rt", ev: "result", seq, rssi: -50 - Math.round(Math.random() * 25), snr: 30, rtt: 8 + Math.round(Math.random() * 6), up_rssi: -52 - Math.round(Math.random() * 25), up_snr: 29 });
        }, m.interval || 1000);
      } else if (m.t === "rt_stop") {
        clearInterval(rtTimer);
        rtTimer = null;
      }
    }
    close() {}
  }
  FakeWS.OPEN = 1;
  window.WebSocket = FakeWS;
  window.mockPeer = (on) => { peerOnline = on; };
})();
