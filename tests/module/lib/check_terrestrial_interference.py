"""Independent band-level oracle for the eight-UE terrestrial fixture.

Read the full resource map of each ordinary DATA emission from test-only PHY
observers before normal transmission/receive decisions. Merge DL emissions into a cell/band on-air union; retain
individual UL emitters. Then integrate the independent interval intersections
and TR 38.901 UMi LOS link budgets. This tests the simulator's band occupancy
abstraction; it does not claim symbol/RB-level asynchronous receiver validity.
The deterministic fixture has all 2D ranges below the UMi LOS breakpoint.
"""
import argparse
import math
import re
from collections import Counter, defaultdict

parser = argparse.ArgumentParser()
parser.add_argument("log")
parser.add_argument("vectors")
parser.add_argument("--mu", required=True, type=int, choices=range(1, 5))
args = parser.parse_args()
TICKS = 10**12
SLOTS = (10**9, 10**9 // 2**args.mu)
FC = (2.0, 2.2)
POSITIONS = {"gnb1": (0.0, 0.0, 10.0), "gnb2": (80.0, 0.0, 10.0)}
for i in range(8):
    POSITIONS[f"ue[{i}]"] = ((20.0 + 10*i) if i < 4 else (21.0 + 10*(i-4)),
                              20.0 if i < 4 else 25.0, 1.5)
SERVING = {f"ue[{i}]": "gnb1" if i in (0, 1, 4, 5) else "gnb2" for i in range(8)}
CARRIER = {f"ue[{i}]": 0 if i < 4 else 1 for i in range(8)}


def ticks(value):
    return round(float(value) * TICKS)


def loss(ue, cell, carrier):
    a, b = POSITIONS[ue], POSITIONS[cell]
    d2 = math.hypot(a[0]-b[0], a[1]-b[1])
    dbp = 4 * (10.0 - 1) * (1.5 - 1) * FC[carrier] * 1e9 / 299792458.0
    assert 10 <= d2 < dbp
    d3 = math.sqrt(sum((x-y)**2 for x, y in zip(a, b)))
    # TR 38.901 table 7.4.1-1, UMi street-canyon LOS, first slope.
    return 32.4 + 21*math.log10(d3) + 20*math.log10(FC[carrier])


def watt(dbm):
    return 10 ** ((dbm - 30)/10)


def rx_power(ue, cell, carrier, direction):
    return (40 if direction == "DL" else 26) + 18 - 2 - loss(ue, cell, carrier)


def overlap(a, b, c, d):
    return max(0, min(b, d) - max(a, c))


def on_air(start, end, instant):
    return start <= instant < end


LINE = re.compile(r"^(\d+(?:\.\d+)?) \S*?\.(gnb\d|ue\[\d\])\.cellularNic\.\S+: (.*)$")
RSRP = re.compile(r"getRSRP - txId=(\d+) - rxId=(\d+) - DIR=(\w+)")
DL = re.compile(r"band (\d+) occupied (\S+) over \[(\S+), (\S+)\]/pwr\[(\S+)\]-int\[(\S+)\]")
UL = re.compile(r"Interference from UE: (\d+) emitted at (\S+) \(weight (\S+)\) on band\[(\d+)\] -int\[(\S+)\]")
OLD = re.compile(r"^band \d+ occupied \d+/pwr|Interference from UE: \d+\(dir")
BAND = re.compile(r"StochasticChannelModel::error direction \w+ node \d+ remote unit \w+ Band (\d+) SNR")
evaluations, current, pending, frames = [], {}, defaultdict(bool), []
for raw in open(args.log, errors="replace"):
    if raw.startswith("TER_FRAME "):
        x = raw.split()
        frames.append(dict(kind=x[1], t=int(x[2]), duration=int(x[3]), tx=int(x[4]), rx=int(x[5]),
                           dir=x[6], carrier=0 if float(x[7]) == 2 else 1,
                           bands=set(int(b) for b in x[9:])))
        continue
    match = LINE.match(raw.rstrip())
    if not match:
        continue
    time, node, message = match.groups()
    key = node
    message = message.strip()
    if message == "StochasticChannelModel::error":
        pending[key] = True
    elif message.startswith("------------ GET SINR"):
        e = dict(t=ticks(time), node=node, data=pending[key], dl=[], ul=[], bands=[], old=0)
        pending[key] = False
        current[key] = e
        evaluations.append(e)
    elif key in current:
        e = current[key]
        match = RSRP.search(message)
        if match and "dir" not in e:
            e["tx"], e["rx"], e["dir"] = int(match[1]), int(match[2]), match[3]
        match = DL.search(message)
        if match:
            e["dl"].append(match.groups())
        match = UL.search(message)
        if match:
            e["ul"].append(match.groups())
        if OLD.search(message):
            e["old"] += 1
        match = BAND.search(message)
        if match:
            e["bands"].append(int(match[1]))

uid = {}
for e in evaluations:
    if e.get("dir") == "DL" and e["node"].startswith("ue"):
        uid[e["rx"]] = e["node"]

errors = []
if len(uid) != 8:
    errors.append(f"only {len(uid)} of eight physical UE identities observed")

# Observations are complete even for frames rejected before the first BLER
# decision (e.g. CQI zero). Receiver observations identify the desired RB map;
# transmitter observations independently identify every possible interferer.
dl_frames, ul_frames = defaultdict(set), defaultdict(set)
emitters_dl, emitters_ul = set(), set()
receives = {}
for frame in frames:
    if frame["kind"] == "RX":
        receives[frame["t"], frame["tx"], frame["rx"], frame["dir"]] = frame["bands"]
        continue
    ue = uid.get(frame["rx"] if frame["dir"] == "DL" else frame["tx"])
    if ue is None:
        errors.append(f"unknown physical emission sender/receiver: {frame}")
        continue
    carrier = CARRIER[ue]
    start, end = frame["t"], frame["t"] + frame["duration"]
    if frame["duration"] != SLOTS[carrier] or start % SLOTS[carrier] != 0:
        errors.append(f"{ue} emission off its independent slot grid/duration: {frame}")
    if frame["dir"] == "DL":
        emitters_dl.add(ue)
        for band in frame["bands"]:
            dl_frames[SERVING[ue], carrier, band].add((start, end))
    else:
        emitters_ul.add(ue)
        for band in frame["bands"]:
            ul_frames[ue, carrier, band].add((start, end))

# DL MAC occupancy is a union, not the number of co-scheduled UEs on that band.
def union(intervals):
    result = []
    for start, end in sorted(intervals):
        if result and start <= result[-1][1]:
            result[-1] = (result[-1][0], max(result[-1][1], end))
        else:
            result.append((start, end))
    return result

dl_intervals = {key: union(intervals) for key, intervals in dl_frames.items()}

vectors, names = defaultdict(list), {}
for raw in open(args.vectors):
    x = raw.split()
    if len(x) >= 4 and x[0] == "vector":
        node = re.search(r"\.(gnb\d|ue\[\d\])\.", x[2])
        if node:
            names[x[1]] = node[1], x[3].split(":")[0]
    elif len(x) == 4 and x[0] in names:
        vectors[names[x[0]]].append((ticks(x[2]), float(x[3])))

counts, worst = Counter(), defaultdict(float)
active_ul = defaultdict(set)
for e in evaluations:
    # Allow startup to establish every UE identity and leave a final slot for
    # the receiver decisions used to reconstruct current CQI emissions.
    if "dir" not in e or not 20*10**9 <= e["t"] <= 110*10**9:
        continue
    ue = e["node"] if e["node"].startswith("ue") else uid.get(e["rx"] if e["dir"] == "DL" else e["tx"])
    if ue is None:
        continue
    carrier, cell = CARRIER[ue], SERVING[ue]
    kind = e["dir"] + (" data" if e["data"] else " CQI")
    counts[kind, carrier, "evals"] += 1
    if e["old"]:
        errors.append(f"{e['t']} {ue} {kind}: used slot-relative lookup")
    bands = sorted(receives.get((e["t"], e["tx"], e["rx"], e["dir"]), set())) if e["data"] else [0, 1]
    totals = defaultdict(float)
    start, end = e["t"] - SLOTS[carrier], e["t"]
    if e["dir"] == "DL":
        other = "gnb2" if cell == "gnb1" else "gnb1"
        for band in bands:
            intervals = dl_intervals.get((other, carrier, band), [])
            occupied = (sum(overlap(a, b, start, end) for a, b in intervals)/SLOTS[carrier]
                        if e["data"] else float(any(on_air(a, b, end) for a, b in intervals)))
            totals[band] = occupied*watt(rx_power(ue, other, carrier, "DL"))
            got = [g for g in e["dl"] if int(g[0]) == band]
            counts[kind, carrier, "bands"] += 1
            if len(got) != 1:
                errors.append(f"{end} {ue} {kind} b{band}: {len(got)} terms, expected one")
                continue
            _, occ, frm, to, power, total = got[0]
            expected_from = start if e["data"] else end
            if ticks(frm) != expected_from or ticks(to) != end or abs(float(occ)-occupied)>1e-5 or abs(float(power)-56)>1e-9:
                errors.append(f"{end} {ue} {kind} b{band}: wrong DL interval/occupancy/power")
            if abs(float(total)-totals[band]) > max(1e-23, totals[band]*1e-5):
                errors.append(f"{end} {ue} {kind} b{band}: interference {total}, expected {totals[band]:.17g}")
    else:
        expected = []
        for other, other_cell in SERVING.items():
            if other_cell == cell or CARRIER[other] != carrier:
                continue
            for band in bands:
                for a, b in ul_frames.get((other, carrier, band), []):
                    weight = overlap(a, b, start, end)/SLOTS[carrier] if e["data"] else float(on_air(a, b, end))
                    if weight:
                        expected.append((other, a, band, weight))
                        totals[band] += weight*watt(rx_power(other, cell, carrier, "UL"))
                        active_ul[carrier].add(other)
        got = [(uid.get(int(g[0])), ticks(g[1]), int(g[3]), float(g[2]), float(g[4])) for g in e["ul"]]
        if len(got) != len(expected):
            errors.append(f"{end} {ue} {kind}: {len(got)} UL terms, expected {len(expected)}")
        for other, emitted, band, weight in expected:
            match = [g for g in got if g[0] == other and g[1] == emitted and g[2] == band]
            counts[kind, carrier, "terms"] += 1
            if len(match) != 1 or abs(match[0][3]-weight)>1e-5:
                errors.append(f"{end} {ue} {kind}: missing/wrong {other} b{band} emitted {emitted}")
        last = {g[2]: g[4] for g in got}
        for band, total in last.items():
            if abs(total-totals[band]) > max(1e-23, totals[band]*1e-5):
                errors.append(f"{end} {ue} {kind} b{band}: interference {total}, expected {totals[band]:.17g}")
    if not bands:
        counts[kind, carrier, "unallocated frames"] += 1
        continue
    noise = watt(-104.5 + (7 if e["dir"] == "DL" else 5))
    expected_sinr = sum(rx_power(ue, cell, carrier, e["dir"]) - 10*math.log10(noise+totals[b])-30 for b in bands)/len(bands)
    statistic = ("rcvdSinr" if e["data"] else "measuredSinr") + e["dir"].title()
    got_sinr = [v for t, v in vectors[ue, statistic] if t == end]
    if not got_sinr:
        if e["data"]:
            # CQI zero / below-BLER-range receptions return after computing
            # interference but before emitting their SINR statistic.
            counts[kind, carrier, "unrecorded data SINR"] += 1
        else:
            errors.append(f"{end} {ue} {kind}: missing recorded SINR")
        continue
    error = min(abs(v-expected_sinr) for v in got_sinr)
    counts[kind, carrier, "SINR"] += 1
    worst[kind, carrier] = max(worst[kind, carrier], error)
    if error > 1e-8:
        errors.append(f"{end} {ue} {kind}: recorded SINR {got_sinr}, expected {expected_sinr:.17g}")

if emitters_dl != set(SERVING) or emitters_ul != set(SERVING):
    errors.append(f"not every UE emitted both directions: DL {sorted(emitters_dl)}, UL {sorted(emitters_ul)}")
for carrier in (0, 1):
    for kind in ("DL data", "DL CQI", "UL data", "UL CQI"):
        if counts[kind, carrier, "SINR"] < 20:
            errors.append(f"too few {kind} SINR checks on carrier {carrier}: {counts[kind,carrier,'SINR']}")
    if len(active_ul[carrier]) < 4:
        errors.append(f"only {len(active_ul[carrier])} independently interfering UL emitters on carrier {carrier}")
for key in sorted(counts):
    print("checked", *key, counts[key])
for key in sorted(worst):
    print("largest SINR discrepancy [dB]", *key, f"{worst[key]:.3g}")
print("DL and UL emitting UEs:", len(emitters_dl), len(emitters_ul))
if errors:
    print(f"Terrestrial multi-UE interference FAILED: {len(errors)} mismatches")
    for error in errors[:30]:
        print(" ", error)
    raise SystemExit(1)
print("Terrestrial multi-UE interference PASS")
