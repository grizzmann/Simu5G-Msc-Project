"""Check UE-local NTN slot timing from a run's scalars, independently of fingerprints.

usage: check_ntn_alignment.py results.sca static|guard

static: one UE 20 km (horizontally) from a satellite 600 km up, DL CBR. The
recorded flight time must equal the spherical slant range over c, every frame
must arrive the guard before its slot boundary, the CBR delay must be whole
slots plus flight time plus guard, and the advised H-ARQ count 6 + floor(2d/T).

guard: two UEs at about 10 deg elevation of a moving satellite with a coarse
position update. ue[0] has the default 10 us guard and must see no late
frame; ue[1] has a 1 us guard, below the flight-time jump of an update, and
the late-arrival count must report it.
"""
import math
import sys
from pathlib import Path

C = 299792458.0
R = 6371000.0
SLOT = 0.001
GUARD = 10e-6


def scalars(path):
    values = {}
    for line in Path(path).read_text().splitlines():
        fields = line.split()
        if len(fields) == 4 and fields[0] == "scalar":
            values[(fields[1].split(".", 1)[1], fields[2])] = float(fields[3])
    return values


def get(values, module, name):
    try:
        return values[(module, name)]
    except KeyError:
        raise SystemExit(f"NTN slot alignment FAILED: missing scalar {module} {name}")


def check(condition, message):
    if not condition:
        raise SystemExit("NTN slot alignment FAILED: " + message)


def slant_range(horizontal, height):
    theta = horizontal / R
    radius = R + height
    return math.hypot(radius * math.sin(theta), radius * math.cos(theta) - R)


values = scalars(sys.argv[1])
mac = "ue[0].cellularNic.nrMac"
if sys.argv[2] == "static":
    d = slant_range(20e3, 600e3) / C
    flight = get(values, mac, "servingFlightTimeMax")
    check(abs(flight - d) < 2e-12, f"flight time {flight!r}, expected {d!r}")
    check(get(values, mac, "slotAlignmentArrivals") > 0, "no frame was received with the shifted timing")
    check(get(values, mac, "slotAlignmentLateArrivals") == 0, "frames arrived after their slot boundary")
    lead = get(values, mac, "slotAlignmentMinLead")
    check(abs(lead - GUARD) < 1e-9, f"smallest lead {lead!r}, expected the guard {GUARD!r}")
    delay = get(values, "ue[0].app[0]", "cbrFrameDelay:mean")
    slots = (delay - d - GUARD) / SLOT
    check(slots > 0.5 and abs(slots - round(slots)) < 1e-6,
          f"CBR delay {delay!r} is not whole slots plus flight time plus guard ({slots!r} slots)")
    advised = get(values, mac, "harqProcessesAdvised")
    check(advised == 6 + math.floor(2 * d / SLOT), f"advised H-ARQ processes {advised!r}")
    print(f"NTN slot alignment static PASS: d = {d * 1e3:.9f} ms, delay = {round(slots)} slots + d + guard")
elif sys.argv[2] == "guard":
    check(get(values, mac, "slotAlignmentArrivals") > 100, "too few frames received with the shifted timing")
    check(get(values, mac, "slotAlignmentLateArrivals") == 0, "frames arrived late with the default guard")
    lead = get(values, mac, "slotAlignmentMinLead")
    check(0 < lead < GUARD, f"smallest lead {lead!r} shows no position-update jump")
    late = get(values, "ue[1].cellularNic.nrMac", "slotAlignmentLateArrivals")
    check(late > 0, "a 1 us guard below the update jump was not reported")
    print("NTN slot alignment guard PASS: 10 us guard on time, 1 us guard reported late")
else:
    raise SystemExit("usage: check_ntn_alignment.py results.sca static|guard")
