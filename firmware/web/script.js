// Groundwave web client // ground-station UI.
// Talks to the node over the WebSocket API described in docs/protocol.md.
// The node is the source of truth for the chat history; this page renders it.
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
    get beep() { return localStorage.getItem("gw-beep") !== "0"; },
    set beep(v) { localStorage.setItem("gw-beep", v ? "1" : "0"); },
  };

  // ------------------------------------------------------------------ formatting
  const pad = (n) => String(n).padStart(2, "0");
  const fmtTime = (ts) => {
    if (!ts) return "--:--:--";
    const d = new Date(ts);
    return `${pad(d.getHours())}:${pad(d.getMinutes())}:${pad(d.getSeconds())}`;
  };
  const fmtDay = (ts) => {
    if (!ts) return "EARLIER · TIME UNSYNCED";
    const d = new Date(ts);
    const iso = `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())}`;
    const t = new Date();
    if (d.toDateString() === t.toDateString()) return `${iso} · TODAY`;
    t.setDate(t.getDate() - 1);
    if (d.toDateString() === t.toDateString()) return `${iso} · YESTERDAY`;
    return iso;
  };
  const fmtAgo = (ms) => {
    if (ms == null || ms < 0) return "NEVER";
    const s = Math.round(ms / 1000);
    if (s < 3) return "NOW";
    if (s < 60) return `T-${s}s`;
    if (s < 3600) return `T-${Math.round(s / 60)}m`;
    return `T-${Math.round(s / 3600)}h`;
  };
  const fmtUptime = (u) => {
    const d = Math.floor(u / 86400), h = Math.floor((u % 86400) / 3600), m = Math.floor((u % 3600) / 60), s = u % 60;
    return d ? `${d}d ${pad(h)}h` : `${pad(h)}:${pad(m)}:${pad(s)}`;
  };
  const callsign = (name) => {
    const words = (name || "?").trim().split(/\s+/);
    if (words.length > 1 && /^\d+$/.test(words[words.length - 1])) return (words[0][0] + words[words.length - 1]).toUpperCase().slice(0, 3);
    if (words.length > 1) return (words[0][0] + words[1][0]).toUpperCase();
    return words[0].slice(0, 2).toUpperCase();
  };
  const linkQuality = (rssi) => (rssi ? Math.max(0, Math.min(100, Math.round(((rssi + 95) / 65) * 100))) : 0);
  const peerName = () => state.status?.peer?.name || (state.info ? `Node ${state.info.node.peer}` : "REMOTE");
  const myName = () => state.info?.node?.name || "LOCAL";

  function escapeHtml(s) {
    return String(s).replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" })[c]);
  }

  let toastTimer = null;
  function toast(text) {
    const t = $("toast");
    t.textContent = text;
    t.classList.remove("hidden");
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => t.classList.add("hidden"), 3200);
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

  const ICON = {
    clock: '<svg viewBox="0 0 24 24"><circle cx="12" cy="12" r="8"/><path d="M12 8v4l2.5 2"/></svg>',
    one: '<svg viewBox="0 0 24 24"><path d="M5 12.5l4.5 4.5L19 7.5"/></svg>',
    two: '<svg viewBox="0 0 24 24"><path d="M2.5 12.5L7 17l9.5-9.5M10.5 15.5L12 17l9.5-9.5"/></svg>',
    warn: '<svg viewBox="0 0 24 24"><path d="M12 3l9.5 17h-19z"/><path d="M12 10v4M12 17v.3"/></svg>',
    mic: '<svg viewBox="0 0 24 24"><rect x="9" y="3" width="6" height="11" rx="3"/><path d="M5.5 11a6.5 6.5 0 0 0 13 0M12 17.5V21"/></svg>',
    eye: '<svg viewBox="0 0 24 24"><path d="M2 12s3.6-6.5 10-6.5S22 12 22 12s-3.6 6.5-10 6.5S2 12 2 12z"/><circle cx="12" cy="12" r="2.6"/></svg>',
  };

  function statusHtml(m) {
    switch (m.st) {
      case "pending":   return `<span class="st tx">${ICON.clock}UPLINKING</span>`;
      case "queued":    return `<span class="st wait">${ICON.clock}HOLD · NO LINK</span>`;
      case "sending":   return `<span class="st tx">${ICON.one}TX</span>`;
      case "delivered": return `<span class="st ack">${ICON.two}ACK</span>`;
      case "seen":      return `<span class="st seen">${ICON.eye}SEEN</span>`;
      case "failed":    return `<span class="st err">${ICON.warn}NO ACK · TAP TO RETRY</span>`;
    }
    return "";
  }

  function buildBubble(m, animate) {
    const div = document.createElement("div");
    const sos = (m.text || "").startsWith(SOS_MARKER);
    div.className = `msg ${m.out ? "mine" : "theirs"} ${m.st}` + (sos ? " sos" : "") + (animate ? " new" : "");
    div.dataset.key = m.key;
    const hdr = m.out
      ? `<span>${sos ? "▲ EMERGENCY SENT" : "▲ UPLINK"}</span><span>${escapeHtml(myName())}</span>`
      : `<span>${sos ? "▼ EMERGENCY" : "▼ DOWNLINK"}</span><span>${escapeHtml(peerName())}</span>`;
    const meta = m.out
      ? `${statusHtml(m)}<span>${fmtTime(m.ts)}</span>`
      : `<span>${fmtTime(m.ts)}</span>` + (m.rssi ? `<span>${m.rssi} dBm</span>` : "") + (m.snr ? `<span>SNR ${m.snr}</span>` : "");
    div.innerHTML = `<div class="hdr">${hdr}</div><div class="body"></div><div class="meta">${meta}</div>`;
    const body = div.querySelector(".body");
    if (m.voice) {
      // Voice messages are recorded with the node's TALK button; the node decodes
      // them to WAV so any phone can play them over plain HTTP.
      body.classList.add("voice");
      const secs = (m.voice.ms / 1000).toFixed(1);
      body.innerHTML = `<span class="vlabel">${ICON.mic}VOICE · ${secs} s</span>`;
      if (m.voice.av && m.id) {
        const a = document.createElement("audio");
        a.controls = true;
        a.preload = "none";
        a.src = `/voice?id=${m.id}`;
        body.append(a);
      } else {
        body.insertAdjacentHTML("beforeend", `<span class="vgone">No longer stored on the node</span>`);
      }
    } else {
      body.textContent = m.text;
    }
    if (m.out && m.st === "failed") {
      div.onclick = () => (m.id ? send({ t: "retry", id: m.id }) : resendTemp(m));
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

  const normalize = (m) => ({ ...m, key: "m" + m.id });
  const SOS_MARKER = "\u{1F198} SOS";

  function upsertMessage(raw, ref) {
    const m = normalize(raw);
    if (ref != null && state.temps.has(ref)) {
      const temp = state.temps.get(ref);
      state.temps.delete(ref);
      list.querySelector(`[data-key="${temp.key}"]`)?.remove();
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
    if (!m.out) {
      notify();
      reportSeen();
    }
  }

  // ------------------------------------------------------------------ audio alert
  let audio = null;
  function notify() {
    if (navigator.vibrate) navigator.vibrate([30, 40, 30]);
    if (!prefs.beep) return;
    try {
      audio = audio || new (window.AudioContext || window.webkitAudioContext)();
      const t = audio.currentTime;
      [0, 0.09].forEach((dt, i) => {
        const o = audio.createOscillator(), g = audio.createGain();
        o.type = "square";
        o.frequency.setValueAtTime(i ? 1760 : 1320, t + dt);
        g.gain.setValueAtTime(0.0001, t + dt);
        g.gain.exponentialRampToValueAtTime(0.05, t + dt + 0.01);
        g.gain.exponentialRampToValueAtTime(0.0001, t + dt + 0.07);
        o.connect(g).connect(audio.destination);
        o.start(t + dt);
        o.stop(t + dt + 0.08);
      });
    } catch (e) { /* audio unavailable */ }
  }

  // ------------------------------------------------------------------ composer
  const input = $("msgInput");
  const sendBtn = $("sendBtn");

  function updateComposer() {
    const n = byteLen(input.value.trim());
    const over = n > state.maxText;
    sendBtn.disabled = !state.connected || n === 0 || over;
    const c = $("counter");
    c.textContent = n > state.maxText - 40 ? `${n}/${state.maxText} B` : "";
    c.classList.toggle("over", over);
    input.style.height = "auto";
    input.style.height = Math.min(input.scrollHeight, 130) + "px";
    input.style.overflowY = input.scrollHeight > 130 ? "auto" : "hidden";
  }

  // Correlation id for the optimistic bubble. Must fit in uint32: the firmware
  // stores and echoes it as an integer (a large double came back rounded and
  // left a duplicate "not delivered" bubble).
  const newRef = () => 1 + Math.floor(Math.random() * 0x7ffffffe);

  function sendMessage() {
    const text = input.value.trim();
    if (!text || byteLen(text) > state.maxText || !state.connected) return;
    const ref = newRef();
    const temp = { key: "t" + ref, ref, out: true, st: "pending", text, ts: Date.now() };
    state.temps.set(ref, temp);
    appendBubble(temp, true);
    updateEmpty();
    scrollToBottom(true);
    if (!send({ t: "send", ref, text })) markTempFailed(ref);
    setTimeout(() => { if (state.temps.get(ref) === temp && temp.st === "pending") markTempFailed(ref); }, 6000);
    input.value = "";
    typingSent = 0;  // the node clears "typing" on send
    clearTimeout(typingIdle);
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

  // ---- typing signal: refresh every 1.5 s while typing, stop when idle/cleared/sent
  let typingSent = 0, typingIdle = null;
  function signalTyping() {
    if (!state.connected) return;
    const hasText = input.value.trim().length > 0;
    clearTimeout(typingIdle);
    if (!hasText) return stopTyping();
    if (Date.now() - typingSent > 1500) {
      send({ t: "typing", on: true });
      typingSent = Date.now();
    }
    typingIdle = setTimeout(stopTyping, 3000);
  }
  function stopTyping() {
    clearTimeout(typingIdle);
    if (typingSent) send({ t: "typing", on: false });
    typingSent = 0;
  }

  // ---- seen: tell the node when this phone is actually showing the chat
  function reportSeen() {
    if (document.visibilityState === "visible" && state.connected && state.messages.some((m) => !m.out)) {
      send({ t: "seen" });
    }
  }
  document.addEventListener("visibilitychange", reportSeen);
  window.addEventListener("focus", reportSeen);

  $("sosBtn").onclick = () => {
    if (!state.connected) return;
    if (!confirm(`Send an EMERGENCY SOS alert to ${peerName()}?`)) return;
    send({ t: "sos" });
    toast("SOS sent");
  };

  sendBtn.onclick = sendMessage;
  input.addEventListener("input", () => { updateComposer(); signalTyping(); });
  input.addEventListener("blur", stopTyping);
  input.addEventListener("keydown", (e) => {
    if (e.key === "Enter" && !e.shiftKey && !e.isComposing) {
      e.preventDefault();
      sendMessage();
    }
  });

  // ------------------------------------------------------------------ header + telemetry
  function setMeter(rssi, online) {
    const q = online ? linkQuality(rssi) : 0;
    const lit = online && rssi ? Math.max(1, Math.ceil(q / 20)) : 0;
    const meter = $("signalBars");
    [...meter.children].forEach((b, i) => b.classList.toggle("lit", i < lit));
    meter.classList.toggle("weak", lit > 0 && lit <= 2);
  }

  function setTm(id, text, cls) {
    const el = $(id);
    el.textContent = text;
    el.className = cls || "";
  }

  function renderHeader() {
    const dot = $("peerDot");
    const viz = $("linkViz");
    const statusText = $("peerStatus");
    if (!state.connected) {
      dot.className = "dot";
      viz.setAttribute("class", "linkviz");
      statusText.textContent = state.restarting ? "NODE REBOOTING…" : "NO UPLINK TO LOCAL NODE";
      setMeter(0, false);
      ["tmRssi", "tmSnr", "tmQ"].forEach((id) => setTm(id, "---"));
      return;
    }
    const s = state.status;
    if (!s) return;
    const p = s.peer;
    $("peerName").textContent = p.name;
    $("peerAvatar").firstElementChild.textContent = callsign(p.name);
    dot.className = "dot " + (p.online ? "on" : "off");
    viz.setAttribute("class", "linkviz " + (p.online ? "up" : "down"));
    if (p.online && p.typing) statusText.textContent = "TRANSMITTING…";
    else if (p.online) statusText.textContent = `LINK UP · ${state.info.transport}`;
    else if (p.ago < 0) statusText.textContent = "NOT ACQUIRED · TX WILL HOLD";
    else statusText.textContent = `LINK LOST · LAST ${fmtAgo(p.ago)}`;
    setMeter(p.rssi, p.online);
    statusText.classList.toggle("typing-status", !!(p.online && p.typing));
    const wasTyping = !$("typing").classList.contains("hidden");
    $("typing").classList.toggle("hidden", !(p.online && p.typing));
    $("typingWho").textContent = p.name.toUpperCase();
    if (p.online && p.typing && !wasTyping) scrollToBottom(false);

    const q = linkQuality(p.rssi);
    const qc = !p.online ? "bad" : q >= 60 ? "good" : q >= 30 ? "warn" : "bad";
    setTm("tmRssi", p.online && p.rssi != null ? `${p.rssi} dBm` : "---", p.online ? qc : "bad");
    setTm("tmSnr", p.online && p.snr != null ? `${p.snr} dB` : "---");
    setTm("tmQ", p.online ? `${q}%` : "LOS", qc);
    setTm("tmPend", String(s.pending), s.pending ? "warn" : "");
    setTm("tmUp", fmtUptime(s.uptime));

    // diagnostics sheet
    $("kvPeerName").textContent = p.name;
    $("kvPeerState").textContent = p.online ? "LINK UP" : "LINK LOST";
    $("kvPeerState").className = p.online ? "good" : "bad";
    $("kvRssi").textContent = p.rssi != null ? `${p.rssi} dBm` + (p.snr != null ? ` · SNR ${p.snr} dB` : "") : "--";
    $("kvAgo").textContent = fmtAgo(p.ago);
    $("kvPending").textContent = s.pending;
    $("kvClients").textContent = s.clients;
    $("kvBatt").textContent = s.batt_pct != null ? `${s.batt_pct}% · ${s.batt_v} V` : "USB power";
    $("kvBatt").className = s.batt_pct == null ? "" : s.batt_pct < 20 ? "bad" : s.batt_pct < 40 ? "warn" : "good";
    $("kvHeap").textContent = `${Math.round(s.heap / 1024)} KB`;
    $("kvUptime").textContent = fmtUptime(s.uptime);
    $("kvRejected").textContent = s.rejected ?? 0;
    $("kvRejected").className = s.rejected ? "warn" : "good";

    if (!!s.rt !== rt.running) rt.setRunning(!!s.rt, false);
  }

  function renderInfo() {
    const i = state.info;
    const mhz = (i.freq / 1e6).toFixed(i.freq % 1e6 ? 1 : 0);
    $("kvNode").textContent = i.node.name;
    $("kvAddr").textContent = `${i.node.addr} → ${i.node.peer}`;
    $("kvTransport").textContent = i.transport;
    $("kvFreq").textContent = `${mhz} MHz`;
    $("kvNet").textContent = i.node.net;
    $("kvSsid").textContent = i.node.ssid;
    $("kvFw").textContent = "Groundwave v" + i.fw;
    renderSecurity();
    setTm("tmFreq", `${mhz} MHz`);
    $("chField").classList.toggle("hidden", i.transport !== "ESP-NOW");
  }

  function renderSecurity() {
    const sec = state.info?.sec;
    if (!sec) return;
    const weak = [];
    if (sec.defaultKey) weak.push("default network key");
    if (sec.wifi === "OPEN") weak.push("open Wi-Fi");
    else if (sec.defaultPass) weak.push("default Wi-Fi password");
    setTm("tmSec", sec.defaultKey ? "DEFAULT KEY" : "AES-256", sec.defaultKey ? "warn" : "good");
    $("kvCipher").textContent = sec.cipher;
    $("kvCipher").className = "good";
    $("kvKey").textContent = sec.defaultKey ? "DEFAULT, CHANGE IT" : "CUSTOM";
    $("kvKey").className = sec.defaultKey ? "warn" : "good";
    $("kvWifi").textContent = sec.wifi === "OPEN" ? "OPEN, NO PASSWORD" : sec.wifi + (sec.defaultPass ? " · DEFAULT PASSWORD" : "");
    $("kvWifi").className = sec.wifi === "OPEN" || sec.defaultPass ? "warn" : "good";
    const b = $("secBanner");
    b.classList.toggle("hidden", weak.length === 0);
    b.textContent = `⚠ INSECURE: ${weak.join(" + ")}. Tap to fix in config.`;
  }
  $("secBanner").onclick = () => $("settingsBtn").click();

  setInterval(() => {
    const d = new Date();
    $("tmClock").textContent = `${pad(d.getUTCHours())}:${pad(d.getUTCMinutes())}:${pad(d.getUTCSeconds())}`;
  }, 1000);

  function setBanner(text) {
    const b = $("banner");
    if (!text) { b.classList.add("hidden"); return; }
    b.textContent = text;
    b.classList.remove("hidden");
  }

  function setConnected(on) {
    state.connected = on;
    input.disabled = !on;
    input.placeholder = on ? "Type a message" : "No uplink to node";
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
      if (!state.restarting) setBanner("⚠ Uplink to local node lost · reconnecting");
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
          toast("Node back online with new config");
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
          reportSeen();
        }
        break;

      case "msg":
        upsertMessage(msg.m, msg.ref);
        break;

      case "status": {
        const prevName = state.status?.peer?.name;
        state.status = msg;
        renderHeader();
        if (prevName !== msg.peer.name) renderAll();  // callsign appears in every bubble header
        break;
      }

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
        $("restartText").textContent = `If this phone doesn't reconnect by itself, join the Wi-Fi “${msg.ssid}” again.`;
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
  for (let c = 1; c <= 13; c++) sCh.add(new Option(`CH ${c} · ${2407 + c * 5}`, c));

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
    $("sKey").value = "";
    $("sKey").type = "password";
    $("keyShow").textContent = "SHOW";
    $("sKey").placeholder = s.customKey ? "Unchanged (custom key set)" : "Default key in use: set one";
  }

  $("keyShow").onclick = () => {
    const k = $("sKey");
    k.type = k.type === "password" ? "text" : "password";
    $("keyShow").textContent = k.type === "password" ? "SHOW" : "HIDE";
  };
  $("keyGen").onclick = () => {
    // 20 chars from an unambiguous alphabet (~100 bits), grouped for easy copying
    const abc = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    const r = new Uint32Array(20);
    crypto.getRandomValues(r);
    const raw = [...r].map((x) => abc[x % abc.length]).join("");
    $("sKey").value = raw.match(/.{1,5}/g).join("-");
    $("sKey").type = "text";
    $("keyShow").textContent = "HIDE";
  };

  $("sOpen").onchange = (e) => { $("sPass").disabled = e.target.checked; };

  function showSettingsError(text) {
    const el = $("settingsError");
    el.textContent = "✕ " + text;
    el.classList.remove("hidden");
  }

  $("settingsForm").onsubmit = (e) => {
    e.preventDefault();
    const open = $("sOpen").checked;
    const pass = $("sPass").value;
    const key = $("sKey").value.trim();
    if (key && (key.length < 8 || key.length > 64)) return showSettingsError("Network key must be 8-64 characters");
    if (!open && pass && pass.length < 8) return showSettingsError("Passphrase needs at least 8 characters");
    if (!open && !pass && $("sPass").placeholder.startsWith("None")) {
      return showSettingsError("Enter a passphrase, or enable Open network");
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
      key,
    });
  };

  $("clearBtn").onclick = () => {
    if (!confirm("Purge the message log stored on this node? Undelivered messages are cancelled.")) return;
    send({ t: "clear" });
    closeSheets();
  };

  // ------------------------------------------------------------------ signal scope (range test)
  const rt = {
    running: false, sent: 0, recv: 0, lost: 0, points: [],
    btn: $("rtStartBtn"), log: $("rtLog"), canvas: $("rtChart"),

    setRunning(on, reset) {
      this.running = on;
      if (on && reset) {
        this.sent = 0; this.recv = 0; this.lost = 0; this.points = []; this.log.innerHTML = "";
        ["rtRssi", "rtUp", "rtRtt"].forEach((id) => { $(id).textContent = "--"; });
      }
      this.btn.textContent = on ? "DISENGAGE" : "ENGAGE";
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
      const t = fmtTime(Date.now());
      if (m.ev === "sent") this.sent = m.seq;
      else if (m.ev === "result") {
        this.recv++;
        this.points.push(m.rssi);
        $("rtRssi").textContent = m.rssi;
        $("rtUp").textContent = m.up_rssi ?? "--";
        $("rtRtt").textContent = m.rtt;
        this.line(`${t}  #${String(m.seq).padStart(4, "0")}  \u25BC ${m.rssi} dBm  \u25B2 ${m.up_rssi ?? "--"} dBm  RTT ${m.rtt} ms`, "ok");
      } else if (m.ev === "timeout") {
        this.lost++;
        this.points.push(null);
        this.line(`${t}  LOST #${String(m.seq).padStart(4, "0")}`, "bad");
      }
      if (this.points.length > 300) this.points.shift();
      this.update();
      if (m.ev !== "sent") this.draw();
    },
    update() {
      $("rtSent").textContent = this.sent;
      $("rtRecv").textContent = this.recv;
      const done = this.recv + this.lost;
      $("rtLoss").textContent = done ? Math.round((this.lost / done) * 100) + "%" : "0%";
    },
    draw() {
      const c = this.canvas, dpr = window.devicePixelRatio || 1;
      const w = c.clientWidth, h = 140;
      if (!w) return;
      c.width = w * dpr;
      c.height = h * dpr;
      const g = c.getContext("2d");
      g.scale(dpr, dpr);
      const css = getComputedStyle(document.documentElement);
      const col = (v) => css.getPropertyValue(v).trim();
      const lo = -100, hi = -20, x0 = 34;
      const y = (v) => h - 12 - ((v - lo) / (hi - lo)) * (h - 24);

      g.font = "10px " + col("--mono");
      g.lineWidth = 1;
      for (let x = x0; x < w; x += 24) { g.strokeStyle = col("--line"); g.beginPath(); g.moveTo(x, 6); g.lineTo(x, h - 6); g.stroke(); }
      [-30, -50, -70, -90].forEach((v) => {
        g.strokeStyle = col("--line-2");
        g.beginPath(); g.moveTo(x0, y(v)); g.lineTo(w, y(v)); g.stroke();
        g.fillStyle = col("--dim");
        g.fillText(v, 4, y(v) + 3);
      });

      const pts = this.points.slice(-60);
      if (!pts.length) {
        g.fillStyle = col("--dim");
        g.fillText("NO SIGNAL DATA · ENGAGE TO BEGIN", x0 + 8, h / 2);
        return;
      }
      const step = (w - x0 - 6) / Math.max(pts.length - 1, 1);
      const cyan = col("--signal");
      g.strokeStyle = cyan;
      g.lineWidth = 2;
            g.beginPath();
      let pen = false, lastX = 0, lastY = 0;
      pts.forEach((v, i) => {
        const x = x0 + i * step;
        if (v == null) { pen = false; return; }
        const yy = y(Math.max(lo, Math.min(hi, v)));
        if (pen) g.lineTo(x, yy); else g.moveTo(x, yy);
        pen = true; lastX = x; lastY = yy;
      });
      g.stroke();
            pts.forEach((v, i) => {
        if (v != null) return;
        g.fillStyle = col("--err");
        g.fillRect(x0 + i * step - 1.5, h - 10, 3, 6);
      });
      if (pen) { g.fillStyle = cyan; g.beginPath(); g.arc(lastX, lastY, 3, 0, Math.PI * 2); g.fill(); }
    },
  };
  rt.btn.onclick = () => rt.toggle();
  window.addEventListener("resize", () => rt.draw());

  // ------------------------------------------------------------------ start
  updateEmpty();
  updateComposer();
  connect();
})();
