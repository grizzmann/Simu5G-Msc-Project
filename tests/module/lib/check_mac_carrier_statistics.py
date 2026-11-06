#!/usr/bin/env python3
"""Checks of MacCarrierStatistics.test: the gNB MAC's per-carrier DL statistics
against the application bytes received, for one UE on the 2 GHz carrier."""
import pathlib
import sys
s = {}
for line in pathlib.Path(sys.argv[1]).read_text().splitlines():
    r = line.split()
    if len(r) == 4 and r[0] == "scalar" and (r[1].endswith(".gnb.cellularNic.mac") or r[2] == "cbrReceivedBytes:sum"):
        s[r[2]] = float(r[3])
rx = s["cbrReceivedBytes:sum"]
acked, offered = s["dlAckedBytes_2000MHz:sum"], s["dlOfferedBytes_2000MHz:sum"]
assert rx > 350 * 1400, s
assert 1.0 * rx < acked < 1.10 * rx, (rx, acked)
assert 0.95 * acked < offered < 1.05 * acked, (offered, acked)
for k in ("dlHarqDropBytes", "dlBufferDropBytes", "dlReleaseDropBytes", "dlReleaseHarqBytes"):
    assert s[k + "_2000MHz:sum"] == 0, (k, s)
assert 0.95 < s["dlConnectedUes_2000MHz:mean"] <= 1.0, s
assert s["dlActiveUes_2000MHz:mean"] <= s["dlConnectedUes_2000MHz:mean"], s
assert s["servedBlocksDl_2000MHz:mean"] > 0, s
print("MAC per-carrier statistics PASS")
