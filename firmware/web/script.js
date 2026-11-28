// Offline Messenger web client. Talks to the node over the WebSocket API
// described in docs/protocol.md. The node is the source of truth for the chat
// history; this page only renders it.
(() => {
  "use strict";

  const $ = (id) => document.getElementById(id);
  const enc = new TextEncoder();
  const byteLen = (s) => enc.encode(s).length;

  // ------------------------------------------------------------------ state
  const state = {
    ws: null,
    connected: false,
    info: null,          // from "init"
    status: null,        // from "status"
    messages: [],        // ordered, from the node
    byId: new Map(),
    temps: new Map(),    // ref -> optimistic message not yet confirmed by the node
    historyBuffer: null,
    restarting: false,
    maxText: 200,
  };

  const prefs = {
    get beep() { return localStorage.getItem("om-beep") !== "0"; },
    set beep(v) { localStorage.setItem("om-beep", v ? "1" : "0"); },
  };

  // ------------------------------------------------------------------ helpers
  const fmtTime = (ts) => (ts ? new Date(ts).toLocaleTimeString([], { hour: "2-digit", minute: "2-digit" }) : "");
  const fmtDay = (ts) => {
    if (!ts) return "Earlier";
    const d = new Date(ts);
    const t = new Date();
    if (d.toDateString() === t.toDateString()) return "Today";
    t.setDate(t.getDate() - 1);
    if (d.toDateString() === t.toDateString()) return "Yesterday";
    return d.toLocaleDateString([], { weekday: "short", day: "numeric", month: "short" });
  };
  const fmtAgo = (ms) => {
    if (ms == null || ms < 0) return "never";
    const s = Math.round(ms / 1000);
    if (s < 3) return "just now";
    if (s < 60) return `${s}s ago`;
    if (s < 3600) return `${Math.round(s / 60)} min ago`;
    return `${Math.round(s / 3600)} h ago`;
  };
  const fmtUptime = (u) => {
    const d = Math.floor(u / 86400), h = Math.floor((u % 86400) / 3600), m = Math.floor((u % 3600) / 60);
    return (d ? `${d}d ` : "") + `${h}h ${m}m`;
  };
  const peerName = () => state.status?.peer?.name || (state.info ? `Node ${state.info.node.peer}` : "Other node");

  let toastTimer = null;
  function toast(text) {
    const t = $("toast");
    t.textContent = text;
    t.classList.remove("hidden");
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => t.classList.add("hidden"), 3000);
  }

  function send(obj) {
    if (state.ws && state.ws.readyState === WebSocket.OPEN) {
      state.ws.send(JSON.stringify(obj));
      return true;
    }
    return false;
  }

  // ------------------------------------------------------------------ chat rendering
  const chat = $("chat");
  const list = $("messages");

  const ICONS = {
    clock: '<svg class="tick" viewBox="0 0 24 24"><circle cx="12" cy="12" r="8"/><path d="M12 8v4l2.5 2"/></svg>',
    one: '<svg class="tick" viewBox="0 0 24 24"><path d="M5 12.5l4.5 4.5L19 7.5"/></svg>',
    two: '<svg class="tick ok" viewBox="0 0 24 24"><path d="M2.5 12.5L7 17l9.5-9.5M10.5 15.5L12 17l9.5-9.5"/></svg>',
    warn: '<svg class="tick" viewBox="0 0 24 24"><circle cx="12" cy="12" r="9"/><path d="M12 7.5v5.5M12 16.2v.3"/></svg>',
  };

  function metaHtml(m) {
    const time = `<span>${fmtTime(m.ts)}</span>`;
    if (!m.out) return time;
    switch (m.st) {
      case "pending":   return time + ICONS.clock;
      case "queued":    return `<span class="state">Waiting for ${escapeHtml(peerName())}</span>` + time + ICONS.clock;
      case "sending":   return time + ICONS.one;
      case "delivered": return time + ICONS.two;
      case "failed":    return `<span>Not delivered · tap to retry</span>` + ICONS.warn;
    }
    return time;
  }

  function escapeHtml(s) {
    return s.replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" })[c]);
  }

  function buildBubble(m, animate) {
    const div = document.createElement("div");
    div.className = `msg ${m.out ? "mine" : "theirs"} ${m.st}` + (animate ? " new" : "");
    div.dataset.key = m.key;
    const text = document.createElement("div");
    text.textContent = m.text;
    const meta = document.createElement("div");
    meta.className = "meta";
    meta.innerHTML = metaHtml(m);
    if (!m.out && m.rssi) meta.title = `${m.rssi} dBm`;
    div.append(text, meta);
    if (m.out && m.st === "failed") {
      div.onclick = () => {
        if (m.id) send({ t: "retry", id: m.id });
        else resendTemp(m);
      };
    }
    return div;
  }

  let lastDay = null;
  function appendBubble(m, animate) {
    const day = fmtDay(m.ts);
    if (day !== lastDay) {
      const d = document.createElement("div");
      d.className = "day";
      d.textContent = day;
      list.append(d);
      lastDay = day;
    }
    list.append(buildBubble(m, animate));
  }

  function renderAll() {
    list.innerHTML = "";
    lastDay = null;
    state.messages.forEach((m) => appendBubble(m, false));
    state.temps.forEach((m) => appendBubble(m, false));
    updateEmpty();
    scrollToBottom(true);
  }

  function replaceBubble(m) {
    const node = list.querySelector(`[data-key="${m.key}"]`);
    if (node) node.replaceWith(buildBubble(m, false));
  }

  function updateEmpty() {
    const none = state.messages.length === 0 && state.temps.size === 0;
    $("empty").classList.toggle("hidden", !none || !state.info);
    $("loading").classList.toggle("hidden", !!state.info);
  }

  const nearBottom = () => chat.scrollHeight - chat.scrollTop - chat.clientHeight < 120;
  function scrollToBottom(force) {
    if (force || nearBottom()) {
      requestAnimationFrame(() => { chat.scrollTop = chat.scrollHeight; });
      $("newPill").classList.add("hidden");
    }
  }
  chat.addEventListener("scroll", () => { if (nearBottom()) $("newPill").classList.add("hidden"); });
  $("newPill").onclick = () => scrollToBottom(true);

  function normalize(m) {
    return { ...m, key: "m" + m.id };
  }

  function upsertMessage(raw, ref) {
    const m = normalize(raw);
    if (ref != null && state.temps.has(ref)) {
      const temp = state.temps.get(ref);
      state.temps.delete(ref);
      const node = list.querySelector(`[data-key="${temp.key}"]`);
      if (node) node.remove();
    }
    const existing = state.byId.get(m.id);
    if (existing) {
      Object.assign(existing, m);
      replaceBubble(existing);
      return;
    }
    state.messages.push(m);
    state.byId.set(m.id, m);
    const wasNear = nearBottom();
    appendBubble(m, true);
    updateEmpty();
    if (m.out || wasNear) scrollToBottom(true);
    else $("newPill").classList.remove("hidden");
    if (!m.out) notify();
  }

  // ------------------------------------------------------------------ sound
  let audio = null;
  function notify() {
    if (navigator.vibrate) navigator.vibrate(50);
    if (!prefs.beep) return;
    try {
      audio = audio || new (window.AudioContext || window.webkitAudioContext)();
      const o = audio.createOscillator(), g = audio.createGain();
      o.type = "sine";
      o.frequency.setValueAtTime(880, audio.currentTime);
      o.frequency.setValueAtTime(1320, audio.currentTime + 0.08);
      g.gain.setValueAtTime(0.0001, audio.currentTime);
      g.gain.exponentialRampToValueAtTime(0.15, audio.currentTime + 0.02);
      g.gain.exponentialRampToValueAtTime(0.0001, audio.currentTime + 0.25);
      o.connect(g).connect(audio.destination);
      o.start();
      o.stop(audio.currentTime + 0.26);
    } catch (e) { /* audio not available */ }
  }

  // ------------------------------------------------------------------ composer
  const input = $("msgInput");
  const sendBtn = $("sendBtn");

  function updateComposer() {
    const n = byteLen(input.value.trim());
    const over = n > state.maxText;
    sendBtn.disabled = !state.connected || n === 0 || over;
    const c = $("counter");
    c.textContent = n > state.maxText - 40 ? `${n}/${state.maxText}` : "";
    c.classList.toggle("over", over);
    input.style.height = "auto";
    input.style.height = Math.min(input.scrollHeight + 2, 130) + "px";  // +2 = top/bottom border
    input.style.overflowY = input.scrollHeight + 2 > 130 ? "auto" : "hidden";
  }

  let refCounter = 0;
  function sendMessage() {
    const text = input.value.trim();
    if (!text || byteLen(text) > state.maxText || !state.connected) return;
    const ref = Date.now() * 100 + (refCounter++ % 100);
    const temp = { key: "t" + ref, ref, out: true, st: "pending", text, ts: Date.now() };
    state.temps.set(ref, temp);
    appendBubble(temp, true);
    updateEmpty();
    scrollToBottom(true);
    if (!send({ t: "send", ref, text })) markTempFailed(ref);
    setTimeout(() => { if (state.temps.get(ref) === temp) markTempFailed(ref); }, 5000);
    input.value = "";
    updateComposer();
    input.focus();
  }

  function markTempFailed(ref) {
    const t = state.temps.get(ref);
    if (!t) return;
    t.st = "failed";
    replaceBubble(t);
  }

  function resendTemp(t) {
    t.st = "pending";
    replaceBubble(t);
    if (!send({ t: "send", ref: t.ref, text: t.text })) markTempFailed(t.ref);
  }

  sendBtn.onclick = sendMessage;
  input.addEventListener("input", updateComposer);
  input.addEventListener("keydown", (e) => {
    if (e.key === "Enter" && !e.shiftKey && !e.isComposing) {
      e.preventDefault();
      sendMessage();
    }
  });

  // ------------------------------------------------------------------ status / header
  function setBars(rssi, online) {
    let lit = 0;
    if (online && rssi) lit = rssi > -55 ? 4 : rssi > -67 ? 3 : rssi > -80 ? 2 : 1;
    [...$("signalBars").children].forEach((b, i) => b.classList.toggle("lit", i < lit));
  }

  function renderHeader() {
    const dot = $("peerDot");
    const statusText = $("peerStatus");
    if (!state.connected) {
      dot.className = "dot";
      statusText.textContent = state.restarting ? "Node restarting…" : "Not connected to your node";
      setBars(0, false);
      return;
    }
    const s = state.status;
    if (!s) return;
    const p = s.peer;
    $("peerName").textContent = p.name;
    $("peerAvatar").textContent = (p.name.trim()[0] || "?").toUpperCase();
    dot.className = "dot " + (p.online ? "on" : "off");
    if (p.online) {
      statusText.textContent = `Online · ${state.info.transport}` + (p.rssi ? ` · ${p.rssi} dBm` : "");
    } else if (p.ago < 0) {
      statusText.textContent = "Not seen yet · messages will wait";
    } else {
      statusText.textContent = `Offline · last seen ${fmtAgo(p.ago)}`;
    }
    setBars(p.rssi, p.online);

    // details sheet
    $("kvPeerName").textContent = p.name;
    $("kvPeerState").textContent = p.online ? "Online" : "Offline";
    $("kvRssi").textContent = p.rssi != null ? `${p.rssi} dBm` + (p.snr != null ? ` · SNR ${p.snr} dB` : "") : "--";
    $("kvAgo").textContent = fmtAgo(p.ago);
    $("kvPending").textContent = s.pending;
    $("kvClients").textContent = s.clients;
    $("kvHeap").textContent = `${Math.round(s.heap / 1024)} KB`;
    $("kvUptime").textContent = fmtUptime(s.uptime);

    const rtRunning = !!s.rt;
    if (rtRunning !== rt.running) rt.setRunning(rtRunning, false);
  }

  function renderInfo() {
    const i = state.info;
    $("kvNode").textContent = i.node.name;
    $("kvAddr").textContent = `${i.node.addr} → ${i.node.peer}`;
    $("kvTransport").textContent = i.transport;
    $("kvFreq").textContent = (i.freq / 1e6).toFixed(i.freq % 1e6 ? 1 : 0) + " MHz";
    $("kvNet").textContent = i.node.net;
    $("kvSsid").textContent = i.node.ssid;
    $("kvFw").textContent = "v" + i.fw;
    $("chField").classList.toggle("hidden", i.transport !== "ESP-NOW");
  }

  function setBanner(text, kind) {
    const b = $("banner");
    if (!text) { b.classList.add("hidden"); return; }
    b.textContent = text;
    b.className = "banner" + (kind ? " " + kind : "");
  }

  function setConnected(on) {
    state.connected = on;
    input.disabled = !on;
    input.placeholder = on ? "Message" : "Not connected to your node";
    updateComposer();
    renderHeader();
  }

  // ------------------------------------------------------------------ websocket
  let retryDelay = 500;
  function connect() {
    const ws = new WebSocket(`ws://${location.host}/ws`);
    state.ws = ws;
    ws.onopen = () => {
      retryDelay = 500;
      send({ t: "hello", time: Date.now() });
      setBanner(null);
    };
    ws.onclose = () => {
      if (state.ws !== ws) return;
      setConnected(false);
      if (!state.restarting) setBanner("Connection to your node lost. Reconnecting…");
      setTimeout(connect, retryDelay);
      retryDelay = Math.min(retryDelay * 1.6, 4000);
    };
    ws.onmessage = (ev) => {
      let msg;
      try { msg = JSON.parse(ev.data); } catch (e) { return; }
      handle(msg);
    };
  }

  function handle(msg) {
    switch (msg.t) {
      case "init":
        state.info = msg;
        state.maxText = msg.maxText || 200;
        if (state.restarting) {
          state.restarting = false;
          $("restartOverlay").classList.add("hidden");
          toast("Node restarted with new settings");
        }
        renderInfo();
        setConnected(true);
        break;

      case "history":
        if (msg.first) state.historyBuffer = [];
        state.historyBuffer.push(...msg.msgs.map(normalize));
        if (msg.done) {
          state.messages = state.historyBuffer;
          state.byId = new Map(state.messages.map((m) => [m.id, m]));
          state.historyBuffer = null;
          renderAll();
        }
        break;

      case "msg":
        upsertMessage(msg.m, msg.ref);
        break;

      case "status":
        state.status = msg;
        renderHeader();
        state.messages.forEach((m) => { if (m.st === "queued") replaceBubble(m); });
        break;

      case "cleared":
        state.messages = [];
        state.byId.clear();
        renderAll();
        break;

      case "error":
        if (msg.ref != null) markTempFailed(msg.ref);
        toast(msg.msg);
        break;

      case "settings":
        fillSettings(msg);
        break;

      case "settings_error":
        showSettingsError(msg.msg);
        break;

      case "settings_saved":
        state.restarting = true;
        closeSheets();
        $("restartText").textContent =
          `If this phone doesn't reconnect by itself, join the Wi-Fi “${msg.ssid}” again.`;
        $("restartOverlay").classList.remove("hidden");
        break;

      case "rt":
        rt.event(msg);
        break;
    }
  }

  // ------------------------------------------------------------------ sheets
  function openSheet(id) { $(id).classList.remove("hidden"); }
  function closeSheets() { document.querySelectorAll(".sheet").forEach((s) => s.classList.add("hidden")); }
  document.querySelectorAll(".sheet").forEach((sheet) => {
    sheet.addEventListener("click", (e) => {
      if (e.target === sheet || e.target.closest("[data-close]")) sheet.classList.add("hidden");
    });
  });
  document.addEventListener("keydown", (e) => { if (e.key === "Escape") closeSheets(); });

  $("peerBtn").onclick = () => openSheet("infoSheet");
  $("rtBtn").onclick = () => { openSheet("rtSheet"); rt.draw(); };
  $("settingsBtn").onclick = () => {
    $("settingsError").classList.add("hidden");
    $("prefBeep").checked = prefs.beep;
    send({ t: "get_settings" });
    openSheet("settingsSheet");
  };
  $("prefBeep").onchange = (e) => { prefs.beep = e.target.checked; if (prefs.beep) notify(); };

  // ------------------------------------------------------------------ settings form
  const sCh = $("sCh");
  for (let c = 1; c <= 13; c++) sCh.add(new Option(`Channel ${c}`, c));

  function fillSettings(s) {
    $("sName").value = s.name;
    $("sAddr").value = s.addr;
    $("sPeer").value = s.peer;
    $("sNet").value = s.net;
    sCh.value = s.ch;
    $("sSsid").value = s.ssid;
    $("sPass").value = "";
    $("sPass").placeholder = s.hasPass ? "Unchanged" : "None (open network)";
    $("sOpen").checked = !s.hasPass;
    $("sPass").disabled = !s.hasPass;
    $("sSound").checked = s.sound;
  }

  $("sOpen").onchange = (e) => { $("sPass").disabled = e.target.checked; };

  function showSettingsError(text) {
    const el = $("settingsError");
    el.textContent = text;
    el.classList.remove("hidden");
  }

  $("settingsForm").onsubmit = (e) => {
    e.preventDefault();
    const open = $("sOpen").checked;
    const pass = $("sPass").value;
    if (!open && pass && pass.length < 8) return showSettingsError("Wi-Fi password needs at least 8 characters");
    if (!open && !pass && $("sPass").placeholder.startsWith("None")) {
      return showSettingsError("Enter a Wi-Fi password, or turn on Open network");
    }
    send({
      t: "save_settings",
      name: $("sName").value.trim(),
      addr: +$("sAddr").value,
      peer: +$("sPeer").value,
      net: +$("sNet").value,
      ch: +sCh.value,
      ssid: $("sSsid").value.trim(),
      pass: open ? "" : pass,
      openNetwork: open,
      sound: $("sSound").checked,
    });
  };

  $("clearBtn").onclick = () => {
    if (!confirm("Delete the chat history stored on this node? Undelivered messages are cancelled.")) return;
    send({ t: "clear" });
    closeSheets();
  };

  // ------------------------------------------------------------------ range test
  const rt = {
    running: false, sent: 0, recv: 0, points: [],
    btn: $("rtStartBtn"), log: $("rtLog"), canvas: $("rtChart"),

    setRunning(on, reset) {
      this.running = on;
      if (on && reset) {
        this.sent = 0; this.recv = 0; this.points = []; this.log.innerHTML = "";
        ["rtRssi", "rtSnr", "rtRtt"].forEach((id) => { $(id).textContent = "--"; });
      }
      this.btn.textContent = on ? "Stop" : "Start";
      this.btn.classList.toggle("stop", on);
      this.update();
      this.draw();
    },
    toggle() {
      if (!state.connected) return;
      if (this.running) send({ t: "rt_stop" });
      else send({ t: "rt_start", interval: +$("rtInterval").value });
      this.setRunning(!this.running, true);
    },
    line(text, cls) {
      const d = document.createElement("div");
      d.className = cls;
      d.textContent = text;
      this.log.prepend(d);
      while (this.log.children.length > 80) this.log.lastChild.remove();
    },
    event(m) {
      if (m.ev === "sent") this.sent = m.seq;
      else if (m.ev === "result") {
        this.recv++;
        this.points.push(m.rssi);
        $("rtRssi").textContent = m.rssi;
        $("rtSnr").textContent = m.snr;
        $("rtRtt").textContent = m.rtt;
        this.line(`#${m.seq}  ${m.rssi} dBm  SNR ${m.snr}  ${m.rtt} ms`, "ok");
      } else if (m.ev === "timeout") {
        this.points.push(null);
        this.line(`#${m.seq}  no reply`, "bad");
      }
      if (this.points.length > 300) this.points.shift();
      this.update();
      if (m.ev !== "sent") this.draw();
    },
    update() {
      $("rtSent").textContent = this.sent;
      $("rtRecv").textContent = this.recv;
      const done = this.recv + this.points.filter((p) => p == null).length;
      $("rtLoss").textContent = done ? Math.round((1 - this.recv / done) * 100) + "%" : "0%";
    },
    draw() {
      const c = this.canvas, dpr = window.devicePixelRatio || 1;
      const w = c.clientWidth, h = 120;
      if (!w) return;
      c.width = w * dpr;
      c.height = h * dpr;
      const g = c.getContext("2d");
      g.scale(dpr, dpr);
      const css = getComputedStyle(document.documentElement);
      const col = (v) => css.getPropertyValue(v).trim();
      const lo = -100, hi = -20;
      const y = (v) => h - 10 - ((v - lo) / (hi - lo)) * (h - 20);
      g.strokeStyle = col("--line");
      g.fillStyle = col("--muted");
      g.font = "10px system-ui";
      g.lineWidth = 1;
      [-40, -60, -80].forEach((v) => {
        g.beginPath(); g.moveTo(28, y(v)); g.lineTo(w, y(v)); g.stroke();
        g.fillText(v, 4, y(v) + 3);
      });
      const pts = this.points.slice(-60);
      if (!pts.length) return;
      const x0 = 30, step = (w - x0 - 4) / Math.max(pts.length - 1, 1);
      g.strokeStyle = col("--accent");
      g.lineWidth = 2;
      g.beginPath();
      let pen = false;
      pts.forEach((v, i) => {
        const x = x0 + i * step;
        if (v == null) {
          pen = false;
          g.save(); g.fillStyle = col("--danger"); g.fillRect(x - 1.5, h - 9, 3, 6); g.restore();
          return;
        }
        const yy = y(Math.max(lo, Math.min(hi, v)));
        if (pen) g.lineTo(x, yy); else g.moveTo(x, yy);
        pen = true;
      });
      g.stroke();
    },
  };
  rt.btn.onclick = () => rt.toggle();
  window.addEventListener("resize", () => rt.draw());

  // ------------------------------------------------------------------ start
  updateEmpty();
  updateComposer();
  connect();
})();
