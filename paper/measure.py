"""Bench measurements for the Groundwave paper (two ESP32 nodes on USB, ESP-NOW build).

    python paper/measure.py COM3 COM4

1. Delivery latency: node 1 sends N messages of 3 sizes; time from the console
   line "[TX] #id queued" to "[TX] #id delivered" (host clock, includes USB-serial latency).
2. Store-and-forward: node 2 is held in reset (RTS high, DTR low) while node 1 queues
   messages; time from node 2's release until each message is delivered.
Latency is the firmware's own measurement (micros() from the transmit attempt that got
through to the ACK being processed on the loop task), printed as "delivered (N us, try k)".
Writes paper/data/latency.csv and paper/data/sf.csv.
"""
import csv
import os
import re
import sys
import time

import serial

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(HERE, "data")
os.makedirs(DATA, exist_ok=True)


def openp(name):
    s = serial.Serial()
    s.port, s.baudrate, s.timeout = name, 115200, 0.01
    s.dtr = False
    s.rts = False
    s.open()
    return s


class Port:
    def __init__(self, name):
        self.s = openp(name)
        self.buf = ""
        self.events = []   # (host time, line)

    def poll(self):
        data = self.s.read(4096).decode("utf-8", "replace")
        if not data:
            return
        now = time.perf_counter()
        self.buf += data
        while "\n" in self.buf:
            line, self.buf = self.buf.split("\n", 1)
            self.events.append((now, line.strip()))


a, b = Port(sys.argv[1]), Port(sys.argv[2])


def pump(t):
    end = time.perf_counter() + t
    while time.perf_counter() < end:
        a.poll()
        b.poll()


def send_and_wait(text, timeout=5.0):
    """Returns (round-trip us, attempts) or (None, None)."""
    start = len(a.events)
    a.s.write((text + "\n").encode())
    mid = None
    end = time.perf_counter() + timeout
    while time.perf_counter() < end:
        a.poll()
        b.poll()
        for t, line in a.events[start:]:
            m = re.match(r"\[TX\] #(\d+) queued", line)
            if m and mid is None:
                mid = m.group(1)
            m = re.match(r"\[TX\] #(\d+) delivered \((\d+) us, try (\d+)\)", line)
            if m and m.group(1) == mid:
                return int(m.group(2)), int(m.group(3))
    return None, None


pump(6)
rows = []
N = 100
for size in (() if "--sf-only" in sys.argv else (16, 100, 200)):
    for i in range(N):
        body = f"m{size}-{i:03d}-"
        text = (body + "x" * size)[:size]
        us, tries = send_and_wait(text)
        rows.append((size, i, "" if us is None else f"{us / 1000:.3f}", "" if tries is None else tries))
        pump(0.15)
    ok = [float(r[2]) for r in rows if r[0] == size and r[2]]
    ok.sort()
    print(f"size {size:3d}: delivered {len(ok)}/{N}, median {ok[len(ok)//2]:.2f} ms, p95 {ok[int(len(ok)*0.95)-1]:.2f} ms, max {ok[-1]:.2f} ms")
with open(os.path.join(DATA, "latency.csv" if rows else os.devnull), "w", newline="") as f:
    w = csv.writer(f)
    w.writerow(["bytes", "seq", "rtt_ms", "attempts"])
    w.writerows(rows)

# store-and-forward
sf = []
for trial in range(5):
    b.s.dtr = False
    b.s.rts = True            # hold node 2 in reset
    pump(9)                   # > PEER_TIMEOUT_MS: node 1 marks the peer offline
    start, start_b = len(a.events), len(b.events)
    for i in range(5):
        a.s.write(f"sf{trial}-{i} queued while offline\n".encode())
        pump(0.3)
    pump(3)
    t_release = time.perf_counter()
    b.s.rts = False           # node 2 boots
    pump(20)
    ids = []
    for t, line in a.events[start:]:
        m = re.match(r"\[TX\] #(\d+) queued", line)
        if m and m.group(1) not in ids:   # a retry prints "queued" again
            ids.append(m.group(1))
    for i, mid in enumerate(ids):
        done = [t for t, line in a.events[start:] if line.startswith(f"[TX] #{mid} delivered")]
        sf.append((trial, i, f"{(done[0] - t_release):.2f}" if done else ""))
    got = sum(1 for r in sf if r[0] == trial and r[2])
    texts = [l for _, l in b.events[start_b:] if l.startswith("[RX]") and f"sf{trial}-" in l]
    print(f"store-and-forward trial {trial}: {got}/{len(ids)} ids delivered, node 2 shows {len(texts)} "
          f"({len(set(texts))} unique); A lines: {[l for _, l in a.events[start:] if l.startswith('[TX]')]}")
with open(os.path.join(DATA, "sf.csv"), "w", newline="") as f:
    w = csv.writer(f)
    w.writerow(["trial", "msg", "seconds_after_peer_release"])
    w.writerows(sf)
for p in (a, b):
    bad = [l for _, l in p.events if any(k in l for k in ("Guru", "panic", "Backtrace"))]
    if bad:
        print("!! crash lines:", bad[:3])
