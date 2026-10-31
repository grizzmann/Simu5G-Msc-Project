"""Grade second-carrier DL interference against independently rebuilt emissions.

Both gNBs have 2 and 2.2 GHz carriers; the target UE uses only 2.2 GHz.
The neighbor UE uses 2 or 2.2 GHz, as selected by --cochannel. Neither carrier
has a second UE or background traffic, so the neighbor's received data frames
identify all its DL emissions. Grade data and synthesized CQI separately, with
flight time enabled and disabled. Integer picoseconds avoid ambiguous slot
boundaries in the zero-delay control.
"""
import argparse
import math
import re
from collections import defaultdict

parser = argparse.ArgumentParser()
parser.add_argument("log")
parser.add_argument("vectors")
parser.add_argument("--delay", type=int, choices=(0, 1), required=True)
parser.add_argument("--cochannel", type=int, choices=(0, 1), required=True)
args = parser.parse_args()

SLOT = 1_000_000_000  # 1 ms in picoseconds
R, C, FC = 6371000.0, 299792458.0, 2.2
POS = {"gnb1": (0.0, 600e3), "gnb2": (400e3, 600e3),
       "ue[0]": (30e3, 0.0), "ue[1]": (360e3, 0.0)}
SERVING = {"ue[0]": "gnb1", "ue[1]": "gnb2"}


def ticks(s):
    return round(float(s) * 1e12)


def slant(ue, gnb):
    x, z = POS[ue]
    bx, bz = POS[gnb]
    angle = abs(bx - x) / R
    return math.hypot((R + bz - z) * math.sin(angle),
                      (R + bz - z) * math.cos(angle) - R)


def delay(ue, gnb):
    return ticks(slant(ue, gnb) / C) if args.delay else 0


def received(ue, gnb):
    # TR 38.811 v15.4.0 eq. 6.6-2; 46 dBm + 30 dBi - 2 dB cable.
    return 74 - (32.45 + 20 * math.log10(FC) + 20 * math.log10(slant(ue, gnb)))


def watt(dbm):
    return 10 ** ((dbm - 30) / 10)


line_pattern = re.compile(r"^(\d+(?:\.\d+)?) \S*?\.(gnb\d|ue\[\d\])\.cellularNic\.\S+: (.*)$")
rsrp_pattern = re.compile(r"getRSRP - txId=(\d+) - rxId=(\d+) - DIR=(\w+)")
timed_pattern = re.compile(r"band (\d+) occupied (\S+) over \[(\S+), (\S+)\]/pwr\[(\S+)\]-int\[(\S+)\]")
old_pattern = re.compile(r"^band (\d+) occupied (\d+)/pwr\[(\S+)\]-int\[(\S+)\]")
decision_pattern = re.compile(r"StochasticChannelModel::error direction \w+ node \d+ remote unit \w+ Band (\d+) SNR")
evaluations, current, pending = [], {}, defaultdict(bool)
with open(args.log) as log:
    for raw in log:
        match = line_pattern.match(raw.rstrip())
        if not match:
            continue
        t, node, message = match.groups()
        message = message.strip()
        if message == "StochasticChannelModel::error":
            pending[node] = True
        elif message.startswith("------------ GET SINR"):
            e = {"t": ticks(t), "node": node, "data": pending[node], "terms": [], "bands": []}
            pending[node] = False
            evaluations.append(e)
            current[node] = e
        elif node in current:
            e = current[node]
            m = rsrp_pattern.search(message)
            if m and "dir" not in e:
                e["tx"], e["rx"], e["dir"] = int(m[1]), int(m[2]), m[3]
            m = timed_pattern.search(message)
            if m:
                e["terms"].append((int(m[1]), float(m[2]), float(m[6]), ticks(m[3]), ticks(m[4])))
            m = old_pattern.search(message)
            if m:
                e["terms"].append((int(m[1]), float(m[2]) != 0, float(m[4]), None, None))
            m = decision_pattern.search(message)
            if m:
                e["bands"].append(int(m[1]))

failures = []
target_ids = {e["rx"] for e in evaluations if e.get("dir") == "DL" and e["node"] == "ue[0]"}
emissions = []
for e in evaluations:
    if e.get("dir") == "DL" and e["data"] and e["node"] == "ue[1]":
        emissions.append((e["t"] - SLOT - delay("ue[1]", "gnb2"), set(e["bands"])))

names, vectors = {}, defaultdict(list)
with open(args.vectors) as vector_file:
    for raw in vector_file:
        z = raw.split()
        if len(z) >= 4 and z[0] == "vector" and ".ue[0].cellularNic.nrChannelModel[0]" in z[2]:
            names[z[1]] = z[3].split(":")[0]
        elif len(z) == 4 and z[0] in names:
            vectors[(names[z[0]], ticks(z[2]))].append(float(z[3]))

counts = defaultdict(int)
worst_sinr = 0.0
for e in evaluations:
    if e.get("dir") != "DL" or e.get("rx") not in target_ids:
        continue
    # Do not reconstruct an emission whose reception ends beyond the run limit.
    if e["t"] > ticks(0.145):
        continue
    kind = "data" if e["data"] else "CQI"
    bands = e["bands"] if e["data"] else [0, 1]
    if not bands:
        failures.append(f"{e['t']} target {kind}: no allocated band found")
        continue
    end = e["t"] - delay("ue[0]", "gnb2")
    start = end - SLOT if e["data"] else end - delay("ue[0]", "gnb1")
    if not e["data"]:
        end = start
    expected_sinrs = []
    for band in bands:
        expected_weight = 0.0
        if args.cochannel:
            for emitted, used_bands in emissions:
                if band not in used_bands:
                    continue
                if kind == "CQI":
                    expected_weight = max(expected_weight, float(emitted <= start < emitted + SLOT))
                else:
                    expected_weight += max(0, min(end, emitted + SLOT) - max(start, emitted)) / SLOT
        terms = [term for term in e["terms"] if term[0] == band]
        if len(terms) != 1:
            failures.append(f"{e['t']} target {kind} band {band}: {len(terms)} terms, expected one")
            continue
        _, weight, power, logged_start, logged_end = terms[0]
        expected_power = expected_weight * watt(received("ue[0]", "gnb2"))
        if abs(weight - expected_weight) > 1e-5:
            failures.append(f"{e['t']} target {kind} band {band}: occupancy {weight}, expected {expected_weight}")
        if logged_start is not None and (abs(logged_start - start) > 1 or abs(logged_end - end) > 1):
            failures.append(f"{e['t']} target {kind} band {band}: wrong emission window")
        if ((power == 0) != (expected_power == 0)
                or (expected_power > 0 and abs(power / expected_power - 1) > 1e-5)):
            failures.append(f"{e['t']} target {kind} band {band}: interference {power}, expected {expected_power}")
        counts[kind + " bands"] += 1
        counts[kind + " occupied"] += expected_weight > 0
        expected_sinrs.append(received("ue[0]", "gnb1")
                              - 10 * math.log10(watt(-104.5 + 7) + expected_power) - 30)
    statistic = "rcvdSinrDl" if e["data"] else "measuredSinrDl"
    actual = vectors[(statistic, e["t"])]
    if not actual or not expected_sinrs:
        failures.append(f"{e['t']} target {kind}: missing SINR")
        continue
    expected_sinr = sum(expected_sinrs) / len(expected_sinrs)
    error = min(abs(value - expected_sinr) for value in actual)
    worst_sinr = max(worst_sinr, error)
    if error > 1e-9:
        failures.append(f"{e['t']} target {kind}: SINR {actual}, expected {expected_sinr}")
    counts[kind + " SINR"] += 1

for key, minimum in {"data bands": 40, "data SINR": 20, "CQI bands": 30, "CQI SINR": 15}.items():
    if counts[key] < minimum:
        failures.append(f"only {counts[key]} {key} checks, require {minimum}")
if len(emissions) < 30:
    failures.append(f"only {len(emissions)} neighbor emissions, require 30")
if args.cochannel and (counts["data occupied"] < 10 or counts["CQI occupied"] < 10):
    failures.append("co-channel run did not exercise enough overlapping transmissions")
print(f"delay={args.delay} cochannel={args.cochannel} neighbor emissions={len(emissions)}")
for key in sorted(counts):
    print(f"checked {key}: {counts[key]}")
print(f"largest SINR discrepancy [dB]: {worst_sinr:.3g}")
if failures:
    print(f"NTN carrier interference FAILED: {len(failures)} mismatches")
    for failure in failures[:25]:
        print("  " + failure)
else:
    print("NTN carrier interference PASS")
