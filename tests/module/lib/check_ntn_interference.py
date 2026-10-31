"""Check multi-cell interference with radio flight time against hand calculation.

usage: check_ntn_interference.py <stdout of the run> <results.vec>

The run (NtnInterferenceTiming.test): two satellites 600 km up and 400 km
apart on one carrier, each serving one static UE, LOS, no shadowing, no
fading, DL and UL traffic in both cells, 1 ms slots, 2 bands. Its channel
models log every interference term at debug level.

Taken from the configuration (the constants below): positions, carrier,
powers, gains, cable loss, noise, slot and slot-alignment guard. Taken from
the run: the time at which every frame was evaluated (its end of reception)
and the bands of every data frame (the decision lines "Band b SNR ..."). With
the flight times of the configured geometry -- slant range on a sphere, by the
law of cosines, over c -- that gives every transmitter's emissions: a data
frame received at t was emitted over [t - slot - d, t - d].

Every interference evaluation is then predicted and compared:
  DL data at a UE: the interfering satellite j's emissions on air at the UE
    during the reception, i.e. j's emissions overlapping
    [t - slot - d_j, t - d_j], weighted by overlap / slot (the window is
    compared at 1 ps, the weight to the 6 printed digits);
  DL CQI at a gNB: j's emission on air at the UE when it finished sending the
    report, t - d_report - d_j (the zero-delay convention of the model);
  UL data at a gNB: every UL emission of the other cell's UE, shifted by its
    own flight time to this gNB, weighted by its overlap with [t - slot, t];
    the emission times must also lie on the UE's shifted slot grid
    (k slots + serving flight time + guard);
  UL CQI at a gNB: the UL emissions on air at the gNB at t.
and the resulting interference power per band (6 printed digits) and the
recorded SINR (the rcvdSinr/measuredSinr vectors, 1e-9 dB): signal from
TR 38.811 eq. 6.6-2 free-space path loss (LOS, no clutter, S band, no
atmospheric term), noise -104.5 dBm + noise figure.

Flight times are rounded to the 1 ps simulation-time resolution, as SimTime
does. The run must contain fractional (non-0, non-1) weights for DL data and
UL data, so that a slot-relative lookup cannot pass.
"""
import math
import re
import sys
from collections import defaultdict

C = 299792458.0
R = 6371000.0
FC_GHZ = 2.0
SLOT = 1e-3
GUARD = 10e-6
ZERO_DELAY = "--zero-delay" in sys.argv[3:]
if ZERO_DELAY:
    GUARD = 0.0
NBANDS = 2
TX_ENB, TX_UE = 46.0, 26.0
G_SAT, G_UE, CABLE = 30.0, 0.0, 2.0
NOISE = -104.5
NF_UE, NF_BS = 7.0, 5.0
POS = {
    "gnb1": (0.0, 0.0, 600e3),
    "gnb2": (400e3, 0.0, 600e3),
    "ue[0]": (30e3, 0.0, 0.0),
    "ue[1]": (360e3, 0.0, 0.0),
}
SERVING = {"ue[0]": "gnb1", "ue[1]": "gnb2"}
GNBS = ("gnb1", "gnb2")
# a run passes only with at least this many checks of each kind
MINIMUM = {"DL data bands": 50, "DL data fractional": 5, "DL CQI bands": 20,
           "UL data terms": 100, "UL data fractional": 50, "UL CQI terms": 10,
           "SINR DL data": 50, "SINR UL data": 50, "SINR DL CQI": 10, "SINR UL CQI": 10}


def slant(a, b):
    s = math.hypot(a[0] - b[0], a[1] - b[1])
    h = abs(a[2] - b[2])
    gamma = s / R
    return math.sqrt(R * R + (R + h) ** 2 - 2 * R * (R + h) * math.cos(gamma))


def flight(ue, gnb):
    if ZERO_DELAY:
        return 0.0
    return math.floor(slant(POS[ue], POS[gnb]) / C * 1e12 + 0.5) / 1e12


def fspl(ue, gnb):
    # TR 38.811 eq. 6.6-2, fc in GHz, d in m
    return 32.45 + 20 * math.log10(FC_GHZ) + 20 * math.log10(slant(POS[ue], POS[gnb]))


def watt(dbm):
    return 10 ** ((dbm - 30) / 10)


def overlap(a0, a1, b0, b1):
    value = max(0.0, min(a1, b1) - max(a0, b0))
    return value if value > 1e-12 else 0.0


def on_air(start, instant):
    # Half-open interval; emission times rebuilt from arrivals can have float
    # rounding at an otherwise exact slot boundary in the zero-delay control.
    return start - 1e-12 <= instant < start + SLOT - 1e-12


def sinr(signal_dbm, noise_w, interference_w):
    return signal_dbm - (10 * math.log10(noise_w + interference_w) + 30)


LINE = re.compile(r"^(\d+(?:\.\d+)?) \S*?\.(gnb\d|ue\[\d\])\.cellularNic\.\S+: (.*)$")
RSRP = re.compile(r"getRSRP - txId=(\d+) - rxId=(\d+) - DIR=(\w+)")
DL_TIMED = re.compile(r"band (\d+) occupied (\S+) over \[(\S+), (\S+)\]/pwr\[(\S+)\]-int\[(\S+)\]")
DL_OLD = re.compile(r"^band (\d+) occupied (\d+)/pwr\[(\S+)\]-int\[(\S+)\]")
UL_TIMED = re.compile(r"Interference from UE: (\d+) emitted at (\S+) \(weight (\S+)\) on band\[(\d+)\] -int\[(\S+)\]")
UL_OLD = re.compile(r"Interference from UE: (\d+)\(dir \w+\) on band\[(\d+)\]")
DECISION = re.compile(r"StochasticChannelModel::error direction \w+ node \d+ remote unit \w+ Band (\d+) SNR")

# ---- the evaluations, in log order ----
evals, current, pending, old_lines = [], {}, defaultdict(bool), []
with open(sys.argv[1], errors="replace") as f:
    for raw in f:
        m = LINE.match(raw.rstrip("\n"))
        if not m:
            continue
        t, node, msg = m.group(1), m.group(2), m.group(3).strip()
        if msg == "StochasticChannelModel::error":   # a data frame's reception decision starts
            pending[node] = True
            continue
        if msg.startswith("------------ GET SINR"):
            e = {"t": float(t), "ts": t, "node": node, "data": pending[node], "dl": [], "ul": [], "bands": []}
            pending[node] = False
            evals.append(e)
            current[node] = e
            continue
        e = current.get(node)
        if e is None:
            continue
        mm = RSRP.search(msg)
        if mm and "dir" not in e:
            e["tx"], e["rx"], e["dir"] = int(mm.group(1)), int(mm.group(2)), mm.group(3)
            continue
        mm = DL_TIMED.search(msg)
        if mm:
            e["dl"].append(mm.groups())
            continue
        mm = UL_TIMED.search(msg)
        if mm:
            e["ul"].append(mm.groups())
            continue
        if DL_OLD.search(msg) or UL_OLD.search(msg):
            old_lines.append(f"{t} {node}: {msg}")
            continue
        mm = DECISION.search(msg)
        if mm:
            e["bands"].append(int(mm.group(1)))

fail = []
if not evals:
    print("NTN interference timing FAILED: no evaluation found in the log")
    sys.exit(0)

# MacNodeIds of the UEs: the receivers of their DL frames
ue_of = {}
for e in evals:
    if e.get("dir") == "DL" and e["node"].startswith("ue"):
        ue_of[e["rx"]] = e["node"]

# ---- every transmitter's emissions, from its data frames ----
dl_emissions, ul_emissions = defaultdict(list), defaultdict(list)
for e in evals:
    if not e["data"] or "dir" not in e:
        continue
    if e["dir"] == "DL":
        ue = e["node"]
        dl_emissions[SERVING[ue]].append((e["t"] - SLOT - flight(ue, SERVING[ue]), set(e["bands"])))
    else:
        ue = ue_of.get(e["tx"])
        if ue is None:
            fail.append(f"{e['ts']} {e['node']}: UL frame of unknown UE {e['tx']}")
            continue
        ul_emissions[ue].append((e["t"] - SLOT - flight(ue, e["node"]), set(e["bands"])))

# ---- the vectors ----
names, vectors = {}, defaultdict(list)
with open(sys.argv[2]) as f:
    for raw in f:
        x = raw.split()
        if len(x) >= 4 and x[0] == "vector":
            module = re.search(r"\.(gnb\d|ue\[\d\])\.", x[2])
            if module:
                names[x[1]] = (module.group(1), x[3].split(":")[0])
        elif len(x) == 4 and x[0] in names:
            vectors[names[x[0]]].append((float(x[2]), float(x[3])))

count = defaultdict(int)
worst = defaultdict(float)
example = {}


def check_sinr(kind, ue, statistic, t, values):
    got = [v for (vt, v) in vectors.get((ue, statistic), []) if abs(vt - t) < 1e-13]
    expected = sum(values) / len(values)
    if not got:
        return
    err = min(abs(g - expected) for g in got)
    count["SINR " + kind] += 1
    worst["SINR " + kind + " [dB]"] = max(worst["SINR " + kind + " [dB]"], err)
    if err > 1e-9:
        fail.append(f"{t:.12f} {ue} SINR {kind}: recorded {got}, expected {expected!r}")


for e in evals:
    if "dir" not in e:
        continue
    t, node = e["t"], e["node"]
    if e["dir"] == "DL":
        ue = node if node.startswith("ue") else ue_of.get(e["rx"])
        if ue is None:
            continue
        gnb = SERVING[ue]
        kind = "DL data" if e["data"] else "DL CQI"
        bands = e["bands"] if e["data"] else list(range(NBANDS))
        total = defaultdict(float)
        for j in GNBS:
            if j == gnb:
                continue
            d_j = flight(ue, j)
            power = TX_ENB + G_SAT + G_UE - CABLE
            received = watt(power - fspl(ue, j))
            if e["data"]:
                frm, to = t - SLOT - d_j, t - d_j
            else:
                frm = to = t - flight(ue, gnb) - d_j
            for b in bands:
                if e["data"]:
                    occ = sum(overlap(s, s + SLOT, frm, to) for s, bs in dl_emissions[j] if b in bs) / SLOT
                else:
                    occ = 1.0 if any(on_air(s, frm) for s, bs in dl_emissions[j] if b in bs) else 0.0
                total[b] += occ * received
                got = [g for g in e["dl"] if int(g[0]) == b]
                if len(got) != 1:
                    fail.append(f"{e['ts']} {node} {kind} band {b}: {len(got)} flight-time terms logged, expected 1"
                                f" (occupancy {occ:.6g} over [{frm:.12f}, {to:.12f}])")
                    continue
                _, g_occ, g_from, g_to, g_pwr, g_int = got[0]
                count[kind + " bands"] += 1
                if 0 < occ < 1:
                    count[kind + " fractional"] += 1
                    example.setdefault(kind, f"{e['ts']} {node} band {b}: window [{frm:.12f}, {to:.12f}], "
                                             f"occupancy {occ:.6f} (logged {g_occ}), interference {total[b]:.6g} W (logged {g_int})")
                w_err = max(abs(float(g_from) - frm), abs(float(g_to) - to))
                worst[kind + " window [s]"] = max(worst[kind + " window [s]"], w_err)
                worst[kind + " weight"] = max(worst[kind + " weight"], abs(float(g_occ) - occ))
                if w_err > 1e-12 or abs(float(g_occ) - occ) > 1e-5 or abs(float(g_pwr) - power) > 1e-9:
                    fail.append(f"{e['ts']} {node} {kind} band {b}: logged occupancy {g_occ} over [{g_from}, {g_to}], "
                                f"pwr {g_pwr}; expected {occ:.6g} over [{frm:.12f}, {to:.12f}], pwr {power}")
                if (total[b] == 0) != (float(g_int) == 0) or (total[b] > 0 and abs(float(g_int) / total[b] - 1) > 1e-5):
                    fail.append(f"{e['ts']} {node} {kind} band {b}: interference {g_int} W, expected {total[b]:.6g} W")
        signal = TX_ENB + G_SAT + G_UE - CABLE - fspl(ue, gnb)
        check_sinr(kind, ue, "rcvdSinrDl" if e["data"] else "measuredSinrDl", t,
                   [sinr(signal, watt(NOISE + NF_UE), total[b]) for b in bands])
    else:
        gnb = node
        ue = ue_of.get(e["tx"])
        if ue is None:
            continue
        kind = "UL data" if e["data"] else "UL CQI"
        bands = e["bands"] if e["data"] else list(range(NBANDS))
        expected, total = [], defaultdict(float)
        for u, emissions in ul_emissions.items():
            if u == ue or SERVING[u] == gnb:
                continue
            d_u = flight(u, gnb)
            received = watt(TX_UE + G_UE + G_SAT - CABLE - fspl(u, gnb))
            for s, bs in emissions:
                a0, a1 = s + d_u, s + d_u + SLOT      # on air at this gNB
                w = overlap(a0, a1, t - SLOT, t) / SLOT if e["data"] else (1.0 if on_air(a0, t) else 0.0)
                if w <= 0:
                    continue
                for b in sorted(bs & set(bands)):
                    expected.append((u, s, b, w))
                    total[b] += w * received
        got = [(ue_of.get(int(g[0])), float(g[1]), int(g[3]), float(g[2]), float(g[4])) for g in e["ul"]]
        if len(got) != len(expected):
            fail.append(f"{e['ts']} {node} {kind}: {len(got)} flight-time terms logged, expected {len(expected)}")
        for (u, s, b, w) in expected:
            match = [g for g in got if g[0] == u and g[2] == b and abs(g[1] - s) < 1e-12]
            if len(match) != 1:
                fail.append(f"{e['ts']} {node} {kind}: no term for {u} emitted at {s:.12f} on band {b} (weight {w:.6g})")
                continue
            count[kind + " terms"] += 1
            if 0 < w < 1:
                count[kind + " fractional"] += 1
                example.setdefault(kind, f"{e['ts']} {node} band {b}: {u} emitted at {s:.12f}, on air at {gnb} from "
                                         f"{s + flight(u, gnb):.12f}, weight {w:.6f} (logged {match[0][3]})")
            worst[kind + " weight"] = max(worst[kind + " weight"], abs(match[0][3] - w))
            if abs(match[0][3] - w) > 1e-5:
                fail.append(f"{e['ts']} {node} {kind}: weight {match[0][3]} for {u} emitted at {s:.12f}, expected {w:.6g}")
        last = {}
        for g in got:
            last[g[2]] = g[4]
        for b, v in last.items():
            if total[b] == 0 or abs(v / total[b] - 1) > 1e-5:
                fail.append(f"{e['ts']} {node} {kind} band {b}: interference {v} W, expected {total[b]:.6g} W")
        signal = TX_UE + G_UE + G_SAT - CABLE - fspl(ue, gnb)
        # both UL statistics are emitted by the UE's channel model
        check_sinr(kind, ue, "rcvdSinrUl" if e["data"] else "measuredSinrUl", t,
                   [sinr(signal, watt(NOISE + NF_BS), total[b]) for b in bands])

# the rebuilt emissions must lie on the transmitters' slot grids, which anchors
# them independently of the arrival times: DL on the gNB grid (k slots), UL on
# the UE's shifted grid (slotAlignment): k slots + serving flight time + guard
for gnb, emissions in dl_emissions.items():
    for s, _ in emissions:
        if abs(s / SLOT - round(s / SLOT)) * SLOT > 1e-12:
            fail.append(f"{gnb} DL emission at {s:.12f} is not on the slot grid")
            break
for ue, emissions in ul_emissions.items():
    d = flight(ue, SERVING[ue])
    for s, _ in emissions:
        k = (s - d - GUARD) / SLOT
        if abs(k - round(k)) * SLOT > 1e-12:
            fail.append(f"{ue} UL emission at {s:.12f} is not k slots + {d:.12f} + guard")
            break

if old_lines:
    fail.insert(0, f"{len(old_lines)} slot-relative interference terms logged, e.g. {old_lines[0]}")
for k, n in MINIMUM.items():
    if ZERO_DELAY and k.endswith("fractional"):
        continue
    if count[k] < n:
        fail.append(f"only {count[k]} checks of '{k}', at least {n} required")

print("flight times [s]: " + ", ".join(f"{u}-{g} {flight(u, g):.12f}" for u in SERVING for g in GNBS))
print("emissions rebuilt: DL " + ", ".join(f"{g} {len(v)}" for g, v in sorted(dl_emissions.items()))
      + "; UL " + ", ".join(f"{u} {len(v)}" for u, v in sorted(ul_emissions.items())))
for k in sorted(count):
    print(f"checked {k}: {count[k]}")
for k in sorted(worst):
    print(f"largest deviation {k}: {worst[k]:.3g}")
for k in sorted(example):
    print(f"example {k}: {example[k]}")
if fail:
    print(f"NTN interference timing FAILED: {len(fail)} mismatches")
    for x in fail[:30]:
        print("  " + x)
else:
    print("NTN interference timing PASS")
