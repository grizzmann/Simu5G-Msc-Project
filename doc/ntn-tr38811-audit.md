# NTN implementation audit after the six corrections

Review date: **2026-10-28**; follow-up corrections and their verification
**2026-10-29**, with the subsequent correctness fixes verified **2026-10-31**
(section 2 below). Reference: **3GPP TR 38.811 v15.4.0 (2020-09)**.
The pre-fix working tree was committed as **`e39b996`** before implementation.
The [2026-10-25 baseline audit](ntn-tr38811-audit-baseline-2026-10-25.md)
preserves the full chapter-6 traceability matrix, 198-entry table comparison,
original diagnostics and pre-fix hashes. Its descriptions of then-current
defects are historical, not the status of the corrected working tree.

This remains a **large-scale TR 38.811-based model with shared Simu5G fading**.
Correcting state ownership, phase accumulation and radio flight time does not
implement or calibrate the complete report channel, satellite receiver or NTN
protocol stack. Background UEs remain explicitly excluded from this study.

The subsequent multi-carrier beacon feature sends one beacon per configured
base-station carrier rather than advertising only the primary carrier.
The UE still accepts beacons only on its own primary carrier and matching
technology. Thus disjoint 2-GHz and 5-GHz UE groups can discover the same
terrestrial/satellite cells, with each beacon retaining its carrier's flight
time. `CarrierGroups` is a runnable four-UE example. This simulator feature
does not add full RAN slice isolation or establish lossless handover; the
dated verification counts below describe their stated earlier snapshots.

Verification on **2026-11-01**: the current debug library passed 44 module
tests with the existing `TwoSessionsPerUe` expected failure. `MultiCarrierBeacons`
requires actual ground/satellite/ground handovers with no intermediate
detachment, own-primary measurements for disjoint single-carrier UEs and a
dual-carrier control, independent flight-time checks and CBR delivery in all
stable serving phases. The same regression fails against the preserved
pre-feature library on the missing secondary beacon; a zero-flight-time
control also passes. The four-UE `CarrierGroups` example completed 22 s;
the 2-GHz group handed directly from cell 1 to cell 2 at 5.052 s and the
5-GHz group at 3.052 s, with application packets received before and after
each handover. This establishes the tested carrier-group discovery/handover
behavior, not zero-loss or calibrated slicing performance. Of 44 selected
fingerprint controls, 42 were identical to their pre-feature local values;
two multi-carrier runs changed only event ingredients, with packet and
statistics ingredients unchanged. The full 226-row suite was not rerun and
stored CI baselines were not replaced.

## Cell coverage cutoffs (2026-11-02)

`terrestrialMaxDistance` (ground gNodeB), `maxSatelliteSlantDistance` and
`minElevationAngle` (satellite gNodeB) already cut a link to 999 dB, but a UE
with `dynamicCellAssociation` still joined an out-of-coverage cell at its
initial scan (at about -937 dBm, detached again by the first beacon
measurement), and the ground cutoff, unlike the satellite parameters, was not in
the first-evaluation agreement check, so the UE's downlink and the gNodeB's
uplink could use two radii. Now the platform footprint is one stateless
predicate (`Tr38811PathLossModel::isCovered`) shared by the link attenuation
and the scan, the scan skips out-of-coverage cells and a UE out of the coverage
of all of them starts unattached (it attaches later through a beacon with
`enableHandover`), and a ground-cutoff mismatch between UE and gNodeB stops the
run. The cutoffs stay off by default (`terrestrialMaxDistance`
and `maxSatelliteSlantDistance` -1 m, 10 degrees minimum elevation), so no
existing configuration changes; the guide's
[coverage section](ntn-channel-model.md#coverage-of-the-cells) gives the footprint
radii (23.9, 26.1 and 25.0 km at 600 km altitude and 600.52 km slant range for
the three geometries). Radius parameters in metres and the 1.3.0 defaults
(5 km, 600.52 km) were deliberately not added.

A review of this change for side effects found a defect in its first version,
now fixed. With the scan alone, a UE that started out of coverage looked attached
to the modules that take the configured cell from the Binder at an earlier init
stage: the stack's attachment ledger (`BearerManagement`, mirrored into `Ip2Nic`)
and the feedback generator. The first uplink packet of such a UE stopped the
run (`UE has no base station to ask`), and the generator went on sensing and
sending for the cell the UE had not joined (220 generator events in the
comparison run, against none for a UE configured without a serving node). The init
branch now tells both, as the start of a detachment does. The same review made
the ground-cutoff check treat any two negative values as equal, retry until the
base station has its channel models, and keep the old test's behavior for a NaN
distance.

Debug verification of the final code: **22 unit tests pass**, including
`NtnCoverage` (145 checks of the boundaries on both sides against closed forms on
a sphere, not the model's geometry, for three altitudes and three geometries),
and **55 module tests pass** with the existing `TwoSessionsPerUe` expected
failure. The `NtnCoverage` module test runs a ground and a satellite gNodeB with
one UE entering and one leaving each footprint, default `minRssi`, CBR in both
directions; the crossing instants come from the closed forms, attachment must
follow the entering UE's crossing and detachment the leaving UE's within
150 ms (observed 40-43 ms), data flow either way only while attached, and the
UE's PHY sends no feedback without a serving cell. It is deterministic across
seed sets. Against the preceding library (HEAD `a998049`, built in a scratch
copy and loaded by path) it fails, for the ground entering UE as cell 1 at 0 s,
none at 0.025 s, cell 1 at 0.665 s instead of none, cell 1; `NtnCoverageMismatch`
fails there too (the run completes with exit code 0 instead of stopping). With
only the feedback-generator call removed, the feedback check fails (111
transmissions while unattached); before the ledger call, the uplink traffic
stopped the run.

Side-effect checks against that HEAD control, all in the debug build: all 226
fingerprint rows give the same results (225 identical completed rows, and
`FileTransfer-D2D` stops identically with its existing H-ARQ error at 5.143 s;
12 completed rows match the stored values and 213 differ, as before, and the
expected CSVs are unchanged); `SatelliteLink`, `LeoPass` and `CarrierGroups` are
bit-identical over their full 2, 20 and 22 s; the multi-cell standalone example
with 10 moving UEs, NtnChannelModel, a cutoff enabled but never exceeded and
handover is bit-identical for downlink and uplink traffic and for both declaration orders of
UEs and gNodeBs. With a 150 m cutoff, UEs that start out of coverage are
bit-identical in all four fingerprint ingredients over 12 s (X2, handover,
traffic in both directions, both declaration orders) to the same UEs configured
without a serving node and without the scan, and so are four dual-connectivity
configurations whose NR leg starts out of coverage. Longer (30 s) runs
completed without errors, with initially unattached UEs attaching later and UEs
that left coverage detaching and reattaching. A UE with
`NtnChannelModel` served by a gNodeB without it runs. The ground-cutoff
mismatch is caught in both declaration orders. Not covered: a UE with an RNI
stats collector (`hasRniSupport`) stops the run on any attach-from-nowhere or
detach in `Binder::moveUeCollector()`, on HEAD too; a dual-connectivity UE whose
NR leg is the anchor stack (`Ip2Nic` chooses it before the scan); and, as before,
the ledger and generator are not updated for a dynamic association to a cell other
than the configured one. This establishes the cutoff, scan, attach and detach
behavior and that default configurations are unchanged. It does not calibrate
coverage or capacity: a cutoff is a step, not an antenna pattern or beam. The
satellite end-to-end case uses the slant-range cutoff (the minimum elevation is
checked in the unit test); a gNodeB without `NtnChannelModel` has no cutoff to
agree with and limits only the UE's downlink; background UEs and background-cell
interference were not examined. The initial-scan order dependence (NaN transmit
power when the UE is declared before its gNodeBs) is unchanged and remains open.

## Foreground RAC band-mask correction (2026-11-01)

The shared LTE/NR foreground RAC loop now copies the caller's common band
mask for each UE before applying that UE's AMC eligibility. The common
mask is unchanged, occupancy remains in the shared allocator, and the
null-mask path owns fresh live storage per iteration. This removes the
accidental intersection of consecutive users' usable bands while preserving
common exclusions and genuine resource competition. Only this RAC call site
was changed; the helper's in-place contract and unrelated retransmission and
background implementations were not broadened. The bug was reproduced in
both this branch and local main before this correction.

The [guide](ntn-channel-model.md#uplink-access-grants-and-per-ue-resource-eligibility)
links the applicable TS 38.300/38.321 clauses. Those standards describe
per-UE allocation/grant handling, not a mandatory work-conserving algorithm
or a guarantee that every UE is scheduled immediately.

Debug verification: 21 unit tests and 53 module tests pass, with the same
`TwoSessionsPerUe` expected failure. `RacBandIsolationLte` and
`RacBandIsolationNr` each run 12 controlled examples on actual initialized
schedulers/allocators, covering disjoint/overlapping profiles in both orders,
common exclusions, no eligible bands for the first user, identical profiles,
real exhaustion, all-reserved resources, null input, pre-existing occupancy
and fallback. They check input-mask preservation, per-UE eligibility,
grant/allocator agreement and no double allocation. Both regressions fail
against the preserved `621e4c3` library; loader traces confirm the control.

A separate real traffic control uses controlled SINR vectors to produce
A's bands 0..2 and B's 3..5. Both requests are pending at 52 ms: A and B now
each get two RBs there, whereas B previously waited until 74 ms. The input
common mask remains intact. A 600-km NTN variant, using colocated stationary
UEs to obtain simultaneous requests, measures 2.001379568-ms service-link
flight time. Both receive grants at 54 ms; B formerly waited until 76 ms.
At 0.3 s the fixed run delivers 18000 bytes per receiver, versus
18000/16000 before. These are MAC/traffic controls with controlled channel
inputs, not channel calibration or universal access-delay expectations.

All 226 fingerprint rows were attempted: 225 complete, 212 equal the
preserved `621e4c3` results and 13 differ in scenarios with uplink access.
Twelve completed rows match the stored CSV and 213 differ. Both NTN example
rows and original/NTN-terrestrial UMa/RMa pairs remain unchanged. The existing
`FileTransfer-D2D` H-ARQ error remains at 5.143 s; no new runtime failures were
introduced in this sweep. No expected fingerprint values were updated.

Raw evidence is in `/private/tmp/simu5g-rac-fix-rhs_l9lm/`: `module.log`,
`unit.log`, `nr-baseline-control.log`, `lte-baseline-control.log`,
`traffic/results.json`, `ntn-traffic/results.json` and
`fingerprint-comparison.json`. Release mode, background UEs, every scheduler
variant and unrelated audit findings are outside this verification.

## Shared handover correction (2026-11-01)

The inherited signal-divisor hysteresis and mixed serving/candidate records
are replaced by the policy documented in the [channel guide](ntn-channel-model.md#beacon-measurements-and-handover-policy).
Hysteresis is a validated nonnegative dB input (default 1 dB), with a separate
signed A3 offset, per-cell measurements and timestamps, optional per-cell
TTT/L3 filtering and finite sample age. Pending automatic reports are
revalidated. Initial RSRP is not mixed with beacon SINR. This is an
A3-inspired model policy, not a complete TS 38.331 reference-signal or NTN
mobility implementation. The existing minimum-coverage and forced-detachment
lifecycle remain distinct from normal better-neighbour selection.

Debug verification: **21 unit tests pass**, including 48 policy checks;
**51 module tests pass**, plus the existing `TwoSessionsPerUe` expected failure.
`HandoverNegativeSinr` uses actual channel calculations at -5/-5.3 dB. It
retains the stronger cell now, and the same fixture against the preserved
pre-change library fails at 0.05001 s by handing to the weaker cell. Loader
traces verify the compared libraries. Eight controlled-measurement UE cases
check completed handovers and exact TTT/filter/latency timelines; separate
regressions cover cross-module forced-detachment timer ownership, sample
expiry, invalid margin and legacy-factor rejection.

The carrier-beacon regression now counts CBR delivery after actual completed
attachments, rather than fixed windows that may belong to a different cell
when timers change. It passes both zero margin/unfiltered/zero TTT and a
1-dB, 80-ms TTT, k=4 profile, with actual NTN delay and ground/satellite/ground
sequences for all three UEs. The enabled profile's sequences complete at
0.93001/2.03001 s (2 GHz) and 0.85001/2.11001 s (5 GHz), and all three actual
serving epochs deliver application packets. These accelerated trajectories
are regressions, not calibrated LEO mobility settings. The 22-s four-UE
`CarrierGroups` example also completes without detachment, handing to the
satellite at 5.05001 s (2 GHz) and 3.05001 s (5 GHz). Latest fresh asynchronous
samples permit decisions before the next satellite beacon arrives; earlier
5.052/3.052-s measurements describe the preceding snapshot.

The final 226-row sweep has **225 runtime completions and one runtime error**.
Of the completed rows, 203 reproduce pre-change commit `cb2a195` and 22
change; 12 match stored CSV values and 213 differ. Original and NTN-terrestrial
UMa/RMa pairs remain equal. No expected fingerprints were changed.

The remaining runtime error is `FileTransfer-D2D`, whose earlier handover
exposes `H-ARQ TX buffer: new process selected for tx is not completely empty`
at 5.143 s. The preserved pre-change library completes it at its old default,
but reproduces the same error at 5.143 s with `hysteresisFactor=0`.
Thus the busy-process failure predates this correction, while its exposure
under the new default is a material behavior change. It remains unresolved;
this verification does not establish that every configuration runs correctly.
No D2D MAC or unrelated audit findings were changed in this handover commit.

Evidence and raw controls: `/private/tmp/simu5g-handover-a3-w4cf9bzd/`:
`unit.log`, `module.log`, `beacon-test.log`, `ntn-filtered-ttt.log`,
`negative-sinr-baseline-control.log`, `real-negative-results.json`,
`fingerprint-comparison.json`, `baseline-zero.log` and
`carrier-groups-cells.json`. Eight initial baseline launches lacked copied
showcase/tutorial inputs; the matching HEAD files were copied and those
launches rerun successfully. The final current sweep used complete inputs.
The initial timer-ownership failure was corrected and covered by
`HandoverForcedDetachment` before this final sweep. No release-mode run or
physical/statistical handover calibration is claimed.

## 1. Status of the six comments

| Comment | Implemented correction | Acceptance evidence |
|---|---|---|
| Independent CQI/reception LOS | UE-owned LOS and movement/elevation redraw anchors per platform and carrier; fixed LOS default. Normalized SF and its RNG are also UE-owned across ordinary link evaluations. | `NtnLosConsistency`: movement/elevation redraws, alternating evaluation order, retained state and both LOS/NLOS outcomes. The original regression failed by 34.3 dB before the fix. |
| Geometry-dependent speed trap | LeoPass uses 6910.888225 m/s surface speed and an adjusted initial x, corresponding to a 7561.733137 m/s circular orbit at 600 km. | Independent circular-speed calculation and geometry/Doppler unit cases updated to the corrected pass. |
| Doppler spread and phase | Compensated-common-shift assumption is default (`satelliteDoppler=false`), using reported UE speed. Paper-style radial Jakes spread remains explicit opt-in. Ordinary NTN phase integrates frequency samples instead of multiplying current frequency by absolute time. Since 2026-10-31 (section 4 item 4) the default `motionSource="mobility"` turns each Jakes path by the reported UE displacement for NTN (`satelliteDoppler=false`) and terrestrial links alike. | Analytic constant/chirp/closest-approach phase tests at several epochs; runtime phase sharing, reported UE velocity and numerical spherical range-rate checks. |
| Evaluator-local gain correction | `getAttenuation()` contains propagation/SF only. Desired and ordinary interference budgets read the physical platform and UE gains through the link hook. Other supported numerical peer settings are checked. | Runtime DL CQI/reception/UL budgets with deliberately conflicting gain copies, interference gain sum and pure propagation loss; inconsistent geometry is rejected. |
| Zero service-link flight time | `PhyBase` direct delivery and `LteChannelControl` broadcasts use the carrier model's selected range/c. Data, feedback and beacons include flight time by default. | Measured DL, UL-feedback and broadcast arrival times; zenith/10-degree values; explicit zero-delay and terrestrial controls; CBR and TCP delivery runs. |
| Missing runtime regressions | Four distributed module regressions complement formula tests and fingerprints. | LOS consistency, complete budgets/state/wiring/delivery, peer rejection and a complete 50,000-byte TCP transfer. |

The inherited terrestrial `StochasticChannelModel` branch still has local LOS
maps. Those were not silently changed while correcting NTN; original/NTN-terrestrial
controls remain equal. A claim that dynamic terrestrial LOS has now been
repaired would be incorrect. Its phase and speed changed on 2026-10-31 by an
explicit, reviewed shared change (section 4 item 4); the original expression
remains available as `motionSource="positionHistory"`.

### Follow-up corrections (2026-10-29)

A review of the corrected tree against `main` found that the phase refactoring
had changed terrestrial results, and that flight time exposed MAC timing and
H-ARQ problems. These were corrected:

| Finding | Correction | Acceptance evidence |
|---|---|---|
| Terrestrial Jakes rounding | The refactoring wrapped `main`'s `phi_d*t - phi_i` in a conditional, `(nan(phase) ? phi_d*t : aoa*phase) - phi_i`. On this FMA target the compiler no longer contracted the terrestrial operand into one fused multiply-add as in `main`, so its rounding changed and the recorded statistics (`sz`) of 50 terrestrial fingerprints moved. Links without an integrated NTN phase evaluate `main`'s statement verbatim again; the NTN product keeps its own statement. | Whole fingerprint suite: all 222 configurations shared with `main` other than the three intentional UL changes below are identical to `main` in all four ingredients; UMa/RMa-38901-Ntn equal UMa/RMa-38901. |
| Slot quantization of flight time | Every MAC acted on the gNB's slot grid, so a DL frame delayed by `d` waited for the next gNB boundary: 1.7 us more flight could cost a whole slot. The NR UE MAC now shifts its ticks by `d` plus `slotAlignmentGuard` (10 us), recomputed each slot (`slotAlignment`, default on); arrivals that miss their boundary are counted and warned. | `NtnSlotAlignment`: DL delay 5 ms + d + guard exactly, no late frames, H-ARQ advice. `NtnSlotAlignmentGuard`: a moving LEO with 100-ms position updates at 10 degrees; the 10-us guard has no late frame, a 1-us guard is reported. Zero-delay and `slotAlignment=false` runs reproduce the previous fingerprints. |
| H-ARQ process count with flight time | The examples' NR default of 5 processes stalled a saturated link (44% of the zero-delay DL throughput at zenith). The UE warns once below about `6 + floor(2d/slot)` and records `harqProcessesAdvised`; the NTN examples use 32 on both ends. | Saturated SatelliteLink DL in 1 s: 1,076,600 B with 5, 2,422,000 B with 10 or 32, 2,430,400 B at zero flight time with 6. |
| Unequal H-ARQ counts accepted | The process id indexes the receiver's array; unequal `harqProcesses` at the two ends corrupted state or read out of bounds. Creating the first H-ARQ buffer of a link now rejects a count mismatch, and an out-of-range id is an error. | `HarqProcessMismatch` (gNB 32, UE 5) and a gNB 5 / UE 8 run fail with the diagnostic; before the fix the run ended normally. |
| Per-cell H-ARQ counts (2026-11-07) | The equal-count rule above forced one count on every cell a UE can be served by, so a terrestrial cell (NR maximum 16) and a satellite cell (NR-NTN maximum 32) could not differ. A base station's `harqProcesses` is now its cell's count and a UE's the most it supports: each link, in both directions and after every handover, uses the cell's count (`LteMacBase::linkHarqProcesses`), and the UE's UL process counter runs over the serving link's processes. A cell above the UE's count is still an error; D2D-capable MACs keep equal counts. | `HarqLinkCount` (gNB 8, UE 16), `HarqLinkCountLte` (eNB 5, UE 8, synchronous UL), `HarqLinkCountHandover` (16 -> 32 -> 16 with DL and UL), `HarqLinkCountD2d`; each fails when the UE's TX buffer, its RX buffer or its UL counter uses the UE's own count. A UE supporting more than its cell gives the same `tplx`, `tilx` and `~tNl` as one configured with the cell's count; all 226 fingerprint runs and the 60 earlier module tests are unchanged. |
| UL PDUs discarded when every process is busy | Shared, inherited defect: a UE given a grant with no free UL process built the PDU and discarded it with its SDUs and BSR. The UE now leaves the data queued; the NR gNB does not grant new data to a UE whose receive processes are all occupied. | `UlHarqNoFreeProcess` (terrestrial, saturated UL, 5 processes): 0 discards, versus 58 on the previous tree. Fingerprints change only where `main` discarded data: MultiCarrier-CBR-UL, SingleCarrier-CBR-UL and UrbanNetwork, with 61, 37 and 3 discarded PDUs in `main` and none now. |
| UL data waits for a new RAC after the first report | The UE MAC triggered a BSR only after a won RAC, and the gNB drains its view of the UE backlog as it grants it, so UL data that arrived while the UE was being served waited for another RAC exchange (at least four flight times, plus H-ARQ round trips of the RAC grant that carries the BSR) and was served in bursts. The UE MAC now has the periodicBSR-Timer of TS 38.321 5.4.5 (`periodicBsrTimer`, default 0s = infinity, the previous behaviour); the NTN examples set sf10, the TS 38.331 9.2.2 default, on the UE's NR leg. A Periodic BSR requests no grant and can cause over-grants. The 10-degree link budget itself (UL CQI 1, about 90% first-transmission error on 14 RBs) and the RA response timing are unchanged. Remaining, inherited: grants carry no H-ARQ process number and the NR UE spends any grant on a pending retransmission first, so with flight time the RAC grant often carries a retransmission instead of the BSR. | Scratch study, one UE, 100-B UL CBR every 20 ms, 32 processes, slot alignment, 6 runs: mean UL delay 127.86 to 67.44 ms (1 ms slots, 10 degrees), 58.18 to 51.57 ms (0.5 ms slots, 10 degrees), 30.95 to 24.26 ms (1 ms slots, near zenith); zero flight time, 1 ms slots, 10 degrees: 41.43 to 31.51 ms. The patched tree reproduces the unpatched fingerprints in 14 configurations (12 terrestrial or D2D with the default 0s; SatelliteLink and LeoPass, downlink only, with the examples' 10 ms) and, with 0s, the UL delays above; `UePeriodicBsr` covers the timer. Seed 0, 2 s: no BSR before the next RAC after 23 of 47 (1 ms slots) and 16 of 97 (0.5 ms) won RACs, 8 of 48 and 5 of 115 with 10 ms, none at zero flight time. |
| Interference ignored flight time | Multi-cell interference used the interferers' current or previous slot whatever the flight time, so with 600 km and 1 ms slots a terrestrial UE's DL interference from a satellite cell came from the satellite's emission two slots after the one arriving (2.0 slots in all 11,373 frames evaluated in the scratch scenario of the change). Once any link has a flight time, DL interference uses each interfering base station's allocation history over the interval whose emissions are on air at the receiver, and UL interference every logged UL emission shifted by its own flight time, both weighted by overlap. Each DL band counts for the slot of the carrier that owns it (on a gNB with mixed numerologies the longer-slot carrier is scheduled only every few MAC TTIs). A UE whose two emissions overlap a reception gets one path-loss evaluation per band, as without flight time (records are grouped per emitter: background UEs of different cells share ids). The histories are kept only when an `NtnChannelModel` has `ntnPropagationDelay=true`. | `NtnInterferenceTiming` and `NtnInterferenceMixedNumerology`: every DL/UL data and CQI term, its window and weight, and the recorded SINR against an independent calculation (spherical slant range/c, eq. 6.6-2), with fractional weights required. The mixed-numerology test fails on the tree without the per-carrier slot (DL occupancy 0.5 instead of 1). Scratch runs with 1 and 0.5 ms slots and 1, 2 and 6 bands: windows within 3e-17 s, SINR within 3e-13 dB. At zero flight time six single-numerology configurations equal the tree before, also with the timed path forced. The single path-loss evaluation per band and interferer follows from the code; the tests' deterministic path loss cannot distinguish it. |
| NtnChannelModel robustness | (a) A link without a UE identity (`NODEID_NONE`, from a coordinate-only caller) failed with "UE 0 not found"; its LOS and shadowing state now stays in the evaluating model. (b) With the UEs declared before the platform, the initial cell scan accepted an ANISOTROPIC platform and the error came only during the run; the check now reads the PHY's `txDirection` parameter. (c) Every `NtnChannelModel` subscribed to every mobility report of the network; one listener per simulation now serves them all. | `NtnLinkWithoutUeId` and `NtnAnisotropicPlatformUeFirst` pass, and fail on the tree before. (c) was checked in scratch runs only (several runs in one process, a run failing at initialization followed by a normal one); there is no module regression for it. |

The slot timing is UE-local: the gNB keeps its grid and the UE's LTE leg and
D2D-capable UEs are not shifted. It models downlink-derived timing for the
service link only; it is not an implementation of TS 38.213 timing advance or
the NR-NTN `K_offset`/`K_mac` scheduling offsets, although the resulting UL
round trip of ceil((2d + guard)/slot) slots is comparable to that offset.

## 2. Physical and implementation interpretation

### Initial 2026-10-31 correction snapshot

The following fixes addressed the six confirmed defects of the earlier
read-only review. The counts and fingerprints in this subsection describe
that snapshot; the subsequent independent review and its resolution follow
below. The modeling scope stated above is unchanged.

| Defect | Correction and regression evidence |
|---|---|
| Wrong-carrier DL interference | All three DL occupancy lookups translate carrier-local bands through the interfering cell's `CellInfo`. Four `NtnInterferenceCarrier*` regressions independently reconstruct emissions and check DL data/CQI interference and SINR, on the second carrier, with delay on/off and matching/different neighbor frequencies. The old code misses 15.2593 dB of interference in the reproduced co-channel reception. |
| LTE NTN UL crash | A new transmission requires a completely empty H-ARQ process; a spare second codeword is insufficient. `LteNtnUlHarq` exercises the default eight-process 600-km LTE link: the pre-fix run aborts at 31 ms; the corrected 0.5-s run delivers 19,600 application bytes without the abort or discarded newly built PDUs. This is delivery evidence, not a throughput calibration. |
| Stale handover state | UE release clears grants, scheduling decisions, access/report timers and initial H-ARQ state. Old grants, RAC responses and late RLC replies are ignored. The old cell removes buffered preambles and receive-HARQ phase; RAC scheduling rejects departed UEs before reading AMC state. `MacHandoverLifecycle` checks teardown, stale UE/cell controls and fresh reattachment. Separate pre-fix probes fail the retained-grant, stale-control, buffered-RAC and late-RLC checks. |
| Ethernet QoS filter crash | Simu5G's `HeaderPacketFilter` makes unindexed protocol/class access select index zero, preserving explicit indices and the remaining INET expression semantics. Both QoS and authored bearer filters use it. The original `EthernetSessionQosRuleFields` now passes; a new unit test checks 14 expression/name-matching cases. External INET is unchanged. |
| D2D dangling reference | `ConnectionControlUeD2D::bearerReleased` retains the peer id in a local value before using `minmax`; its references remain valid throughout their use. The changed source builds without the former dangling-reference diagnostic. |
| Shadowing distance after a speed change | NTN shadowing uses cumulative distance through UE mobility reports, with a separate UE-owned anchor for each link. `NtnShadowingMobility` checks start/stop, peer sharing, travel between evaluations and out-and-back motion. It passes after the fix and fails against the saved pre-fix library when starting after a stop. Curved motion still needs adequate report sampling. |

Related interference safeguards now use emission histories even at zero delay
when numerologies differ (`NtnInterferenceMixedNumerologyZeroDelay`). Retention
is sized before pruning from a conservative bound on future flight time over
declared mobility regions, rather than the largest previously observed delay.
`NtnInterferenceHistoryRetention` checks that both real DL allocations and UL
emissions remain available when a longer delay is first evaluated later.
That first retention implementation kept all history for unbounded moving
regions and warned through `EV_WARN`. The subsequent review measured memory
growth and found that the warning was hidden in default Cmdenv express mode.
The finite contract below replaces that fallback.

At this snapshot the rebuilt debug library passed all **20 unit tests** and
**34 module tests**.
`TwoSessionsPerUe` remains an explicit expected failure: multiple simultaneous
PDU sessions need session identity/resources carried through the UE and core
classification, SDAP and bearer lifecycle. No special case or changed expected
result was used to hide that unfinished feature. Generated checks and control
builds are under `/private/tmp/simu5g-careful-fixes-812w0t8s/`.

The complete fingerprint suite ran all **226 configurations without runtime
errors**. A fresh isolated `main` build ran its **222** configurations too:
**217** shared configurations were identical in all ingredients. The three
earlier UL corrections still change MultiCarrier-CBR-UL, SingleCarrier-CBR-UL
and UrbanNetwork. FileTransfer-DL_UL (`lte/test_handover`) and MultiCell-CBR-UL
(`nr/test_numerology`) also differed. The initial attribution of both changes
to MAC lifecycle/H-ARQ corrections was not established by selective controls
and is withdrawn. The subsequent review found an interference-dependent
change in MultiCell-CBR-UL, detailed below. FileTransfer-DL_UL delivered the
same 2,526,168 receiver-application bytes within 15 s in both trees; equal
bytes do not establish the cause of its changed event trajectory (attributed
by the selective controls below). These terrestrial stored values
already differ from local `main` and are left for the matching CI environment
to re-record. Both UMa/RMa original/NTN-terrestrial pairs remain identical;
their equal `sz` mismatch also occurs on the fresh `main` build.

After the independent regressions passed, the intentional `LeoPass` baseline
was updated to `3bb4-836e/tplx;8962-8739/tilx;bb52-e429/~tNl;b3b9-2579/sz`.
Both NTN fingerprints then pass a fresh rerun; SatelliteLink is unchanged.
Against the stored CSVs for that snapshot, 14 of 226 configurations matched and 212 differed
on this machine. A separate 20-s LEO/terrestrial scenario with four moving UEs
and bidirectional CBR traffic completes all 12 seeds on both the saved pre-fix
and patched libraries. That stress case did not reproduce the old crashes;
the negative lifecycle probes provide the direct before/after evidence.

### Resolution of the subsequent shared-code review

The user-supplied primary reference is
`/Users/grishanpradhan/Downloads/38811-f40.doc`, with SHA-256
`88fa9b28cc982a93affc40ec207bf17cfc25a83113c64ac2e3681532880620d6`.
A fresh extraction confirms **TR 38.811 v15.4.0 (2020-09)** and a fresh
comparison finds **198 table values with zero mismatches**. Section 6.5.1
describes drop-based simulations and baseline coefficient generation using
TR 38.901. Table 6.10.1-1 distinguishes required and optional channel features
(including required gas absorption for Ka D1/D4); table 7.1-1 gives evaluation
assumptions and interference concerns. These clauses do not validate
Simu5G's emission-window bookkeeping, history retention or protocol timing.
Embedded equations in the DOC were not treated as absent when omitted by
plain-text extraction.

The independent review of the initial snapshot measured the following
`nr/test_numerology` MultiCell-CBR-UL shifts. These are **pre-resolution
measurements**, with `u=0` run for 20 s and `u=1..4` for 10 s; they are not
calibration targets for the corrected implementation.

| `u` | Mean UL delay, reviewed tree / `main` (ms) | Mean UL H-ARQ error rate, reviewed tree / `main` |
|---|---|---|
| 0 | 24.53 / 24.75 | 0.0752 / 0.0776 |
| 1 | 13.52 / 8.69 | 0.0494 / 0.0241 |
| 2 | 13.13 / 7.63 | 0.0526 / 0.0139 |
| 3 | 15.23 / 6.32 | 0.0504 / 0.0135 |
| 4 | 12.53 / 6.21 | 0.0537 / 0.0163 |

Received throughput stayed near the offered 40,000 B/s. The mixed-numerology
delay and error-rate shifts are material despite that throughput agreement.
Disabling both UL and DL interference made the reviewed tree and `main`
identical at `u=0` and `u=2`; the October 29 library matched `main` at `u=2`
and `u=4`. This establishes an interference-dependent change, but does not
by itself isolate every changed code path or rule out a MAC/interference
interaction at `u=0`. The mixed-numerology timed-history trigger is inactive
there. A higher error rate alone does not establish either a correction or a
regression.

The matched emitted-frame oracle now exists: `TerrestrialInterferenceMu1..4`
run eight terrestrial NR UEs (two per cell per carrier, carriers of
numerology 0 and `u`, simultaneous DL and UL traffic, fixed TR 38.901 UMi LOS,
no fading or shadowing). Test-only PHY observers record the transmitted and
received frames; the checker rebuilds the emissions and recomputes every DL/UL
data and CQI interference term and SINR independently. All four pass with
the current library. They establish that the shared implementation computes
the intended overlap-weighted emission-window interference for those
configurations. This supports the bookkeeping in those deterministic
fixtures; it does not establish calibration of the larger moving-UE study
against a symbol-level reference. The table describes the pre-motion-change
behavior, reproduced by `motionSource="positionHistory"`. A later 10-s local
`u=2` control with the new default `mobility` gives 21.33 ms mean application
delay and 0.1111 mean UL H-ARQ error, versus 13.13 ms and 0.0526 in
compatibility mode. The old table is not a statement of the current default's
results.

Selective controls on the pre-motion-change 2026-10-31 snapshot attribute the
two remaining unexplained terrestrial changes. With both interference flags
off, that snapshot and `main` give identical MultiCell-CBR-UL fingerprints at
`u=0` and `u=2`. These controls do not assert equality of the later default
reported-motion phase with `main`.
FileTransfer-DL_UL still differs with interference off; in a scratch copy of
the current tree, disabling only the released-link state reset of
`LteMacUe::deleteQueues` (grants, report/access timers, H-ARQ index) restores
`main`'s fingerprint exactly, while disabling the whole-process UL H-ARQ
check does not change it. Its trajectory change is therefore the intended
stale-handover correction, with equal application bytes.

Correction of the MultiCell-CBR-UL attribution: MultiCell-CBR-UL changes only through two MAC fixes together. Selective controls in scratch copies give main's 19d7-e195 only with both the released-link reset of LteMacUe::deleteQueues and the UL scheduler guard against granting a UE with no free receive process reverted (6240-9596 and c1d8-38a1 with one reverted). After its handover the UE's H-ARQ process now equals the new gNB's, where main is offset by two. The emission-window interference is inactive at u=0, so the earlier attribution to it was wrong. With interference
off the MAC fixes do not alter its trajectory, which is why that control
matched `main`.

History retention now follows the finite contract in the
[guide](ntn-channel-model.md#radio-range-and-propagation-delay). Automatic
`Binder.interferenceHistoryMaxDelay=-1s` derives a finite future bound only
when a platform can add flight time. A stationary terrestrial base station
below the NTN threshold keeps no flight history, regardless of an infinite
UE region. Ordinary mixed-numerology terrestrial history is bounded to 3 ms.
For a potential delayed link with no finite automatic range bound, an explicit
finite nonnegative maximum is required; initialization fails visibly even in
express mode. An explicit limit reserves history from startup for dynamic
platforms, and every computed delay is checked against the reservation.
There is no unlimited-history fallback. The retention regression now checks
both necessary old emissions and removal after the finite horizon, rather
than requiring unnecessarily old data to remain forever.

Re-measured with the current library: `UMa-38901-Ntn` with a moving UE peaks
at 128 MB after 200 s both with finite and with infinite (`-inf`/`inf`)
constraint areas (previously 128 against 177 MB). `LeoPass` with infinite
constraint areas stops at initialization with the Binder error in default
express mode. The current library passes 20 unit tests and 42 module tests
(`TwoSessionsPerUe` remains the one expected failure). Of the 222 fingerprint
configurations shared with a `main` build, 217 are identical in all four
ingredients and all 226 finish without runtime errors; the five differences
are those listed above. SatelliteLink and LeoPass pass their stored values
with this debug build; UMa/RMa-38901-Ntn equal UMa/RMa-38901. The module
runner includes `tests/module/lib` so that test-local headers shared by
several tests (such as `TerrestrialInterferenceProbes.h`) compile.

A platform model with `ntnPropagationDelay=false` and a UE model with `true`
used to abort at the UE's first uplink frame with the Binder's request to
reserve `interferenceHistoryMaxDelay` for dynamic platforms, because that
frame precedes the link's first attenuation evaluation. A UE model now checks
the link's parameters when it first computes an uplink flight time, so the
precise "inconsistent 'ntnPropagationDelay'" error is reported
(`NtnInconsistentPropagationDelay`, which fails on the previous library). The
check is cached and draws no random numbers: all 226 fingerprints are
identical to the previous library. The opposite mismatch was already reported
precisely, and setting the reservation never let the asymmetric link run.

The LeoPass baseline is specific to the arm64 debug build. OMNeT++'s release
flags include `-ffp-contract=off`, and a debug build with that flag keeps
LeoPass's trajectory but changes its `sz` from the stored `b3b9-2579` to
`8f1c-6d79`; SatelliteLink is unaffected. The same build reproduces 14 more
stored CI rows than the normal debug build (and loses 2), so the CI baselines
were most likely computed without contraction. LeoPass therefore needs to be
re-recorded in the CI environment, as the five terrestrial rows do; see
`tests/fingerprint/README`. This is a reproducibility matter, not a change
of the modeled behavior.

The historical source hashes in section 5 retain their October 29 label.
They are not the identity of this later working tree. A completed commit's
Git tree identifies the packaged source snapshot; required headers and their
users must be delivered together. Parametric `eNodeB.ned` mobility was already
committed in `9ebe3a7`, and directly supports moving platforms. The Ethernet
filter and D2D lifetime changes are separable from NTN propagation.

### LOS and shadowing

TR 38.811 table 7.1-1 assumes outdoor LOS satellite operation. Section 6.6.1
also provides LOS probabilities, so optional dynamic LOS remains useful. The
fix is shared ownership, including redraw anchors, rather than merely changing
the default. Ordinary UL/DL evaluations on the same carrier now consult the
same large-scale LOS/SF state. Fast-fading realizations retain the simulator's
directional ownership convention.

Shadowing remains `sigma(elevation, LOS) * z`. Its UE-movement evolution is a
custom Simu5G-style exponential update using the cumulative reported UE path,
corrected on 2026-10-31 to handle stops and velocity changes. A stationary
UE can retain the same normalized deviate while the satellite moves. The
4096-draw runtime check verifies the Urban S-band LOS marginal (table 6.6.2-2,
sigma=4 dB), not calibrated state duration, spatial or temporal correlation.
Initial candidate scans now use the actual evaluating UE identity, including
before its UE-list registration, so an anonymous NTN realization is not created.

### Geometry and speed

Spherical horizontal separation is a surface arc. Under the nonrotating-Earth,
constant-height great-circle convention:

```text
v_orbit = sqrt(mu/(R+h))
v_surface = v_orbit * R/(R+h)
R=6371000 m; h=600000 m; mu=3.986004418e14 m^3/s^2
v_orbit=7561.733136873 m/s; v_surface=6910.888224791 m/s
```

LeoPass is a short local linear-track approximation, not an ephemeris. General
2D playground motion still does not preserve a global surface-speed norm.
Flat modes retain the paper's Cartesian Doppler projection.
`flatElevationSphericalRange` deliberately mixes flat elevation/Doppler with
spherical range; its Doppler is not the derivative of its propagation range.

### Doppler and phase

The paper extension is Pradhan and Dawadi, *Evaluation of integrated framework
for terrestrial-LEO 5G networks with new radio dual connectivity*, Discover
Networks 2:24 (2026), section 3.2.5, equations 13-14,
[DOI 10.1007/s44354-026-00039-w](https://doi.org/10.1007/s44354-026-00039-w).
It feeds the magnitude of relative radial speed to Jakes spread. That option
does not represent a signed carrier-frequency offset or receiver impairment.

TR 38.811 section 6.7.1 describes UE-induced Jakes spread and an additional
satellite shift; section 6.9.2 applies the additional shift to all TDL taps.
The default now assumes that common shift is compensated. Neither default
UE-driven Jakes nor optional paper spread implements the report's full fading.
The model has no residual CFO, ICI or tracking-loop simulation.

The old phase implied a frequency proportional to
`f_D(t)+(t-0.001)*f_D'(t)`. `DopplerPhase` instead integrates sampled frequencies
with the trapezoidal rule and shares DL phase history. Its first sample defines
the phase origin. Sharp turns, coarse updates or long intervals without channel
evaluations need adequate sampling; integration is numerical, not an exact
orbital phase solver. Large satellite spread can still strongly decorrelate
sampled fading when the paper option is deliberately enabled.

Since 2026-10-31 the trapezoidal history is used only for the paper option
(and for NTN links with `motionSource="positionHistory"`). With the defaults,
path `i` turns by `(fc/c)(cos a_i, sin a_i).D(t)`, `D(t)` being the UE
displacement integrated from its reported velocities and `a_i` a uniform
azimuth: section 6.8.1's receive-side term for fixed arrival directions,
whose per-path frequencies form the Jakes spectrum of section 6.7.1. The
transmit-side term is common to all paths because the satellite departure
spreads are zero (NOTE 8 of the section 6.7.2 tables), i.e. the compensated
satellite shift, which does not change `|H|^2`. `NtnDopplerSpeed` checks the
spherical radial speed of a static UE in the orbital plane against
`v_sat (R/(R+h)) cos(alpha)` of sections 6.7.1/6.9.2 at 10-89 degrees.

### Endpoint gains and supported configuration

The actual platform's `antennaGainSatellite` and actual UE's
`antennaGainUeSatellite` determine the link gains. Other copies are ignored.
Gains remain constant by default, without UE pointing patterns. The platform's
optional `satelliteBeamwidth` adds the section-6.4.1 Bessel pattern of one beam
pointing at its nadir (see the user guide); it is off by default.

Geometry, LOS, attenuation, shadowing, fading, noise/cable and flight-time
settings must agree between physical peers. The implementation rejects
unsupported disagreement on first evaluation, while permitting different
physical endpoint gains. This is not support for arbitrary independent
per-endpoint propagation/noise profiles. Carrier bands/numerology must also
match. Global identity fallback still uses a nearest registered platform when
legacy coordinate-only callers provide no platform identity.

### Service-link flight time

`ntnPropagationDelay=true` adds selected range/c at emission to the active
direct and broadcast paths, independently of frame transmission duration.
At 600 km it gives **2.001385 ms** at zenith and **6.443242 ms** at 10 degrees.
Setting it false at both ends supplies an explicit zero-flight-time control.
Terrestrial flight time remains zero under the existing simulator abstraction.

This is a frozen-endpoint service-link calculation. Receiver interception
during flight, Earth rotation, a regenerative satellite's feeder/backhaul path
and a bent-pipe gateway are not implemented. Core/X2 delays remain separately
configured and are not automatically substitutes for those missing paths.

## 3. Fresh verification

Matching OMNeT++ 6.4.0, INET 4.7.0 and Simu5G debug environments were sourced.
The modified production library was rebuilt, and generated tests/results were
kept outside the repository under `/private/tmp/ntn-six-fixes-00166a_u/`.

| Check | Result and scope |
|---|---|
| `Tr38811PathLoss` | 2516 graded formula/table cases and 3 model checks passed. |
| `NtnDopplerSpeed` | 67 graded cases and 58 geometry checks passed, including independent range derivatives and corrected pass inputs. |
| `NtnDopplerPhase` | 914 analytic phase checks passed: constant frequency, chirp, closest approach, different time origins and continuous same-time changes. |
| `NtnLosConsistency` | Passed movement/elevation redraws, both evaluation orders, state retention and both LOS/NLOS outcomes. |
| `NtnRuntime` | Passed DL/UL/SINR budgets, endpoint/interference gains, pure loss, SF sharing/marginals, fading/phase sharing, mobility wiring and actual flight paths. |
| `NtnInconsistentParameters` | Rejected mismatched geometry with the intended diagnostic. |
| `NtnTcpDelivery` | A real 50,000-byte TCP transfer completed over the delayed satellite service link. |
| `SatelliteLink` | 2 s, 14440 events; deterministic DL SINR remains 17.461098346777987 dB; all 100 CBR packets delivered. |
| Zero-delay control | Original full SatelliteLink fingerprint reproduced; all 100 packets delivered; mean application delay 5 ms versus 8 ms with flight time (before the UE-local slot timing of 2026-10-29; now 7.012601 ms). |
| `LeoPass` | Full 20-s mixed moving-pass run completed, 193067 events. |
| Paper-spread pass | Full 20-s explicit `satelliteDoppler=true` run completed, 189218 events. |
| UMa control pair | Original and NTN-terrestrial produced identical 127075 events and all computed fingerprint components. |
| RMa control pair | Original and NTN-terrestrial produced identical 127398 events and all computed fingerprint components. |

The CBR application-delay difference includes slot/protocol alignment; it is
not a direct measurement of range/c and was not used as its formula oracle.
Actual frame-arrival assertions independently check flight time to simulation
time precision. The TCP regression establishes delivery of one transfer, not
calibrated throughput, congestion control or all NTN timer settings.

UMa/RMa still exhibit **equal statistics (`sz`) differences for both the
original and NTN-terrestrial models** in this environment. Their first three
stored components match. This is not evidence of a terrestrial regression,
and it is not a claim that every stored terrestrial fingerprint passes.
(The 2026-10-29 comparison with a `main` build showed that part of this `sz`
difference did come from the branch: the Jakes rounding corrected above. All
four controls now equal `main`'s own local values; the remaining difference
from the stored values is the environment's.)

Fingerprints are updated only for intentionally changed NTN behavior, after
the independent budget/state/phase/delivery assertions passed. They remain
reproducibility guards, not physical-validation evidence.

### Verification of the 2026-10-29 corrections

Debug builds with OMNeT++ 6.4.0 and INET 4.7.0 on macOS (arm64). Controls
were built in scratch copies of `main`, of the tree before the follow-up
corrections and of intermediate trees. A control's library was loaded by its
path (`opp_run -l`, as `bin/simu5g` and the fingerprint runner do): an
`opp_test` executable resolves the Simu5G library by its install name, which in
a copied tree can still name the repository's library, so a module test run in
a copy is not by itself a control.

| Check | Result and scope |
|---|---|
| Fingerprint suite | All 226 runs of `simulations.csv` and `simulations_d2d.csv` complete without error. Against a `main` build, 219 of the 222 shared configurations are identical in all four ingredients; MultiCarrier-CBR-UL, SingleCarrier-CBR-UL and UrbanNetwork differ intentionally (section 1). Against the tree before the interference, periodic-BSR and NtnChannelModel corrections, all 226 are identical. Against the stored values, SatelliteLink and LeoPass pass; 212 runs do not reproduce their stored values on this machine, as 210 of `main`'s 222 do not; the other two are UMa- and RMa-38901-Ntn, which equal UMa- and RMa-38901. |
| Module tests | 24 of 26 pass, among them `NtnInterferenceTiming`, `NtnInterferenceMixedNumerology`, `NtnLinkWithoutUeId` and `NtnAnisotropicPlatformUeFirst`. `EthernetSessionQosRuleFields` fails with "Object (inet::EthernetFcs) has no member named 'dest'", identically on `main`; `TwoSessionsPerUe` is an expected failure. |
| Unit tests | 19 of 19 pass, `UePeriodicBsr` among them. |
| Interference, analytic | Scratch two-satellite scenario (600 km up, 400 km apart, one UE per cell, DL and UL traffic, LOS, no shadowing or fading): with 1 and 0.5 ms slots and 1, 2 and 6 bands, and with a second 0.5 ms carrier on the gNBs, every DL/UL data and CQI interference term and every recorded SINR agrees with an independent calculation (windows within 3e-17 s, weights within the 6 printed digits, SINR within 3e-13 dB). The tree without the per-carrier slot gave DL occupancy 0.5 where 1 is right on the mixed-numerology gNBs. At zero flight time six single-numerology configurations give the previous fingerprints, also with the timed evaluation forced and its history kept. |
| Cost | GEO scratch scenario (two platforms, 8 UEs, 10 s, vector recording off): 10.38 s user CPU against 9.47 s before the interference correction (+10%; +19% before the flight time and node existence were cached per interferer, with the same 717,790 events), peak RSS 132 MB in both. A simulation without an `NtnChannelModel` that has `ntnPropagationDelay=true` keeps no history; UMa-38901-Ntn, which has one but no platform, keeps a 3 ms history that is never read. |
| Handover stress | See section 4 item 6: only the two inherited handover errors occurred, at a rate not distinguishable from the tree before. |
| Smoke | All 276 configurations of the `omnetpp.ini` files under `simulations/` and `showcases/`, run 0, 2 s: 223 reach their limit and 53 end with an error (configurations without a network, and the `cars` configurations, whose Veins dependency is not installed), the same as on the tree before; `main` differs only in the four NTN configurations it does not have. |

The last code change, the grouping of UL emissions per emitter (background
UEs of different cells share ids; a scratch three-cell run with two such UEs
now reproduces all 144 interference totals and SNR decisions of the previous tree), came
after the module, unit and smoke runs above; the fingerprint suite (226 runs,
identical) and the 13 NTN and H-ARQ module tests (all pass) were repeated
after it.

The scratch material was kept outside the repository:
`v2-analytic/` (analytic interference scenario and `analyze.py`), `v2-stress/`
and `v2-stress-src/` (GEO, handover and multi-carrier runs), `v2-review/`,
`v2-tests/`, `allcfg/` (smoke results `main.txt`, `w2.txt`, `w3.txt`),
`fixed3-src/tests/fingerprint/` (final fingerprint run) and `main-src/` (the
`main` control).

### Verification of the reported-motion Doppler (2026-10-31)

Debug build, arm64. `TerrestrialDoppler` (new) checks the displacement phase
of DL CQI and reception against an independent `(cos, sin) v t fc/c`, the
reported speed, equal and ever-changing fading, and shadowing redraws after
2.5 m of reported travel; in compatibility mode it records 196 zero speeds,
4 spikes and 193 frozen fading samples of 200 evaluations. `NtnRuntime` checks
the NTN UE displacement phase and CQI/reception agreement. Unit tests: 20 of 20
pass; module tests: 43 pass and `TwoSessionsPerUe` is the expected failure.

All 226 fingerprint runs finish without error in both modes. With
`motionSource="positionHistory"` they are identical to the tree before the
change. With the default, 61 rows change, all with moving UEs; the others have
static UEs, fading and shadowing off, or trajectories that do not depend on
the channel draws. UMa/RMa-38901-Ntn still equal UMa/RMa-38901, and
SatelliteLink (static UE) still passes. A debug build without floating-point
contraction keeps all 226 trajectories (`tplx`, `tilx`, `~tNl`) of the normal
debug build in both modes. LeoPass's default value
`5990-aa67/tplx;f41f-93c7/tilx;ee01-2eb8/~tNl;724b-d055/sz` is the same in
both builds. The stored CSV is unchanged: the changed rows, LeoPass included,
must be recorded in the CI environment (`tests/fingerprint/README`).

### Carrier widths and CQI feedback (2026-11-01)

A review of the multi-carrier code found that carriers of different widths
gave wrong CQI feedback. The faulty code also exists on local `main` at
`07689fa`. Two places sized
per-band CQI by the cell's primary carrier (`CellInfo`'s lowest frequency)
instead of by the carrier the report belongs to:

- `PhyEnb` built one `LteFeedbackComputationRealistic` with the primary width
  ("compute feedback for the primary carrier only / TODO") and used it for the
  SINR vector of every carrier;
- `LteAmc` (and `D2dAmcHelper`) created every carrier's summary-feedback
  buffers with the primary width.

With a narrow primary, a wider carrier's report was cut to the primary's
width and the AMC could never allow its upper bands. With a wide primary, a
narrower carrier's report read past the end of its SINR vector (undefined
behavior; six phantom bands with CQI 1 in the reproduction), and the AMC then
asked `CellInfo::getCellwiseBand` for bands past the carrier.

Correction: the feedback computation takes its band count from the SINR vector
it is given; `LteAmc` and `D2dAmcHelper` size each carrier's histories with
`getCarrierNumBands(carrier)`; `LteSummaryBuffer` rejects a per-band report of
another length instead of truncating it; `CellInfo::getCellwiseBand` rejects
`index == numBands`, which it used to map onto the next carrier's first band.
`LteAmc::getSystemNumBands()` still returns the primary width.

Evidence, debug build, seed 0, against a control of the same tree with only
the nine changed source files restored from pre-fix commit `f2ed6ea`:

| Check | Before | After |
|---|---|---|
| `UnequalCarrierWidthCqi` (6/12 and 12/6-band cells, stationary UE, Jakes fading, SINR rebuilt independently) | fails: 6 CQIs on the 12-band carrier; 12 on the 6-band one, six of them read past its SINR vector | passes: 72 band CQIs and the allowed bands equal |
| 10-UE CBR on `test_multiCarrier` at its 1 MB/s offered load, 3 s, 12/6 bands, UL | aborts at 0.173 s in `CellInfo::getCellwiseBand` ("band [7] ... carrier [6]") | completes, 2.972 MB delivered |
| the same, 12/6 DL | completes, 2.964 MB (an earlier scratch build of the same code aborted at 0.013 s: the phantom bands are undefined behavior, so the outcome varies by build) | completes, 2.968 MB |
| the same, 6/12 DL / UL | 2.968 / 2.974 MB | 2.970 / 2.970 MB |
| saturated DL (20 MB/s offered), 3 s, 6/6 and 12/12 | 1.68 and 3.34 MB/s | 1.68 and 3.34 MB/s, identical bytes |
| saturated DL, 6/12 | 1.66 MB/s: the same as 6/6, the 6 extra bands unused | 2.49 MB/s, about 18/12 of the 6/6 value |
| saturated DL, 12/6 | 2.16 MB/s | 2.50 MB/s |

These measure what the scheduler can allocate under saturation, not NR
throughput calibration; delivered bytes at the example's load are equal to
within noise wherever the unfixed code completes.

Regression checks on the corrected working tree, debug build, 2026-11-01: 20
unit tests pass; 45 module tests pass (the earlier 44 plus `UnequalCarrierWidthCqi`)
with the existing `TwoSessionsPerUe` expected failure. All 226 fingerprint
configurations completed, and all 226 are identical to the same tree built with
the nine files restored from `f2ed6ea` (including the D2D rows and the two
`test_multiCarrier` rows), so the correction changes no existing equal-width
example. This is a control comparison; it does not make the stored CSV values match (see section 5
and `tests/fingerprint/README`).

Not covered: schedulers or allocators that assume equal widths for reasons
other than CQI (only the shipped CBR DL/UL runs above exercise them); a dedicated
D2D run with unequal widths (the D2D change is mechanical and the D2D
fingerprints are unchanged); `LteAllocatorBestFit` still initializes its band
map from `getSystemNumBands()`, which is harmless because its default entries
equal the initial ones.

## 4. Remaining problems and limits

1. **Interference modeling and coverage:** emission-window evaluation now covers
   both flight time and mixed numerologies at zero delay, with correct
   per-carrier DL band mapping and future-bounded history retention (2026-10-31).
   Remaining: the CQI instant is a convention; power is averaged linearly over
   a reception, without symbol-level asynchrony, ICI or timing advance;
   interferer positions are evaluated at the current time. Background-UE
   receptions, background-cell interference and D2D remain slot-relative and
   outside the validated NTN study. UL carrier aggregation with different
   numerologies still delivers no UL data in the previous study, also on
   `main`; these fixes do not implement that missing feature. Single-UE NTN
   fingerprints do not validate multi-cell interference or per-UE statistics.
   A conservative finite future horizon can increase CPU/memory, but retention
   no longer grows without bound: unknown delayed-link bounds require an
   explicit finite maximum at initialization, and every actual delay is checked.
2. **CQI timestamp semantics:** feedback now travels with flight time, but CQI
   is synthesized at the gNB when feedback arrives, using the supplied UE
   coordinate and current local model state. It is not a timestamped UE-side
   measurement with a fully modeled measurement/transport age. This limits
   claims about CSI aging and adaptive coding under rapid fading.
3. **Protocol calibration:** the H-ARQ process count is now checked and
   advised, UE slot timing follows the received downlink, UL data is no longer
   discarded for lack of a process and the NTN examples enable the periodic
   BSR (section 1). Remaining: grants carry no H-ARQ process number, so the
   RAC grant can carry a retransmission instead of the BSR; the UL delay with
   flight time stays well above the zero-delay value (67 ms against 32 ms with
   the periodic BSR, 1 ms slots, 10 degrees, in the study of section 1);
   feedback evaluation, RLC timers, handover and transport need study-specific
   validation over the desired delay/elevation/load range. In a GEO scratch
   scenario (two platforms, 8 UEs, 32 processes against 244 advised, 500 B
   per 20 ms DL per UE) only 35-39% of the offered DL arrived within 10 s with
   flight time (mean DL delay 0.27 s), before and after the interference
   correction, against nearly all of it at zero flight time; that scenario was
   not rerun. A minimal GEO probe on 2026-10-31 identified one mechanism:
   SatelliteLink with the platform at 35,786 km, `antennaGainSatellite=60dBi`
   (to close the budget; not a GEO antenna claim), fixed LOS, no fading, one
   100-B packet per 20 ms, 6 s. With zero flight time all 300 packets arrive;
   with flight time 278 arrive, 8 being the in-flight tail and 14 lost
   mid-run in pairs. In this run each transport block carried the last
   segment of one RLC SDU and the first segment of the next. When a block
   failed, its H-ARQ retransmission arrived about 0.24 s later (one flight
   round trip plus processing), after the NR RLC UM `t_Reassembly` (default
   80 ms) had expired and moved the reassembly window past both SDUs, so the
   receiver discarded the retransmitted segments (TS 38.322 section 5.2.2.2).
   With `t_Reassembly=1s` 292 arrive (only the tail is missing). This is
   standard RLC behavior with a terrestrial timer default, not an RLC defect;
   complete SDUs bypass the window and would only arrive late. The largest
   TS 38.331 `t-Reassembly` value (200 ms) is below a GEO round trip; Rel-17
   NTN can disable H-ARQ feedback per process instead, which is not modeled.
   The 600-km examples are not affected: with 1-ms slots the three allowed
   retransmissions (`maxHarqRtx`) take about 60 ms even at 10 degrees.
   Successful short CBR/TCP runs do not establish that the complete protocol
   stack is NTN-ready.
4. **Terrestrial Doppler, changed 2026-10-31:** `main` estimated UE speed from
   the positions at the last two channel evaluations. Positions change only at
   mobility updates, so a moving UE had speed 0 at most evaluations and spikes
   after each update; Jakes fading froze, then jumped, and shadowing used the
   spiky speed. The default `motionSource="mobility"` now uses the reported
   velocities: the Jakes phase of path i is (fc/c)(cos a_i, sin a_i).D(t)
   (TR 38.811 section 6.8.1, fixed arrival directions), and shadowing
   decorrelates over the reported travelled distance (`TerrestrialDoppler`).
   `motionSource="positionHistory"` reproduces all 226 previous fingerprints.
   Default mode changes 61 rows, all with moving UEs and channel-dependent
   trajectories; they need CI re-recording. Remaining: dynamic terrestrial LOS
   is still instance-local; background UEs keep the position history; the base
   station is taken as fixed; vertical UE motion does not add Doppler.
5. **Physical scope:** full LMS/Loo/Rician or NTN GSCM/CDL/TDL fading, antenna
   beams/polarization, ephemerides, feeder links and receiver tracking remain
   absent. Ka still requires a traceable frequency-dependent P.676 gas input;
   its zero default and warning are not an automatic absorption calculation.
   Outdoor/clear-sky baseline assumptions are legitimate and are not defects.
6. **Coverage gaps:** the regressions do not calibrate temporal statistics,
   accelerated/orbital mobility, many satellites/carriers, co-located identity
   fallback, sustained multi-UE UL interference or every handover/in-flight
   combination. Background UEs remain excluded; optional background-cell
   interference retains the separately documented NTN limitations. Moving UEs
   that hand over previously hit two inherited errors, addressed by the
   2026-10-31 lifecycle guards and deterministic regressions: (i)
   `std::out_of_range: map::at` from `LteSchedulerEnbUl::racschedule` through
   `LteAmc::existTxParams`, for a RAC request left at the old gNB, which also
   occurs on `main` in a terrestrial-only scenario (4 of 24 seeds with 16
   moving UEs); (ii) `check_and_cast(): Cannot cast nullptr to type
   'simu5g::LteMacBase *'` in `LteMacUe::createTxHarqBuffer`, when a grant is
   used after detachment. The formerly unguarded cast of (ii) came from `main`,
   where 36 terrestrial runs did not trigger it; it occurs with flight time on
   the trees before and after the 2026-10-29 corrections. In a scratch LEO plus
   terrestrial scenario (4 moving UEs, about 14 handovers in 20 s) 5 of 24
   seeds ended with one of them, against 4 of 24 on the tree before the
   interference correction.
7. **D2D lifetime finding, fixed 2026-10-31:** the peer value now outlives
   the references returned by `minmax` in `bearerReleased()`. This fixes the
   concrete C++ lifetime defect; it does not calibrate NTN D2D channels.
8. **Other inherited defects found on 2026-10-29, not changed:**
   - With the UEs declared before the base stations, the initial cell scan
     reads a candidate's transmit power before its PHY has set it (`RSSI from
     cell 1: nan dB`), so among several candidates the first listed is always
     selected; also on `main`, and not NTN-specific.
   - `PhyUe::findCandidateEnb` does not free its probe frame when the channel
     model throws (an undisposed-object message at the error exit only).
   - Deleting a UE at run time through the ScenarioManager crashes in
     `ConnectionControlEnb::otherLegOf`, called from
     `ConnectionControlUe::finish`, also without these corrections.
   - Fading evaluated with `cqiDl=true` for a link without a UE identity
     dereferences the null map that `obtainUeJakesMap(NODEID_NONE)` returns; no
     shipped caller does this (coordinate-only attenuation has no fading).
   - The periodicBSR-Timer and `bsrRtxTimer_` now stop at link teardown
     (2026-10-31). Remaining on a D2D-capable UE:
     `D2dUeMacBase::buildStandaloneBsr` counts only D2D connections, cancels a
     zero report without restarting the timer, and a Periodic BSR can be
     appended to a PDU addressed to a D2D peer; the timer is off by default
     and the shipped D2D examples do not set it.

See the [guide](ntn-channel-model.md) and [examples](../simulations/ntn/README.md)
for configuration and the [historical audit](ntn-tr38811-audit-baseline-2026-10-25.md)
for unchanged clause-by-clause large-scale/reference assessments.

## 5. Verified snapshot and reproducibility

The historical NTN fingerprints were recorded after the 2026-10-29 slot
timing (section 1) and checked against the final rebuilt library, which
passed them in full; the later corrections of that day change neither:

- SatelliteLink: `86ad-ebd3/tplx;ea9c-96b5/tilx;4d87-6e7a/~tNl;82bf-fea7/sz`.
- LeoPass: `e21c-8930/tplx;bd5a-6cdb/tilx;5ae9-7150/~tNl;e468-0388/sz`.

The 2026-10-31 fixes supersede that LeoPass value with
`3bb4-836e/tplx;8962-8739/tilx;bb52-e429/~tNl;b3b9-2579/sz`, verified as
described in section 2. SatelliteLink retains its value above.

The following SHA-256 values identify the reviewed working-tree sources
changed under `src/simu5g/` (2026-10-29); they are provenance, not permanent
expected test checksums.

| File | SHA-256 |
|---|---|
| `common/binder/Binder.cc` | `ac9466ac17b1eb6f544d873d9c71c3afdfd34f3b9d24b72806a4d472527b12cd` |
| `common/binder/Binder.h` | `4ece1f935300bc999b906e6624d425bbed1cba9b0ac506cc0c6e0433c3693942` |
| `stack/d2d/mac/NrMacUeD2D.ned` | `ad0b455e681a0572e4c85a1cf125d04963badcc66a5b754fecd83bed22e2ffba` |
| `stack/d2d/mac/harq/LteHarqBufferRxD2D.cc` | `c0a1263e65088e48ff1ac547e09fb51489413b1662df03d2416b558a09acf5f3` |
| `stack/mac/LteMacBase.cc` | `9043b33468dfffb515dcfe25dbc9a8220ad3668f97b4f97f40a0380bebe934b4` |
| `stack/mac/LteMacBase.h` | `b70e30db1d0b7eb82a8dc57f11b267738d19913f830a45e9dc7d167f6835cf4f` |
| `stack/mac/LteMacEnb.cc` | `01e13258c40523586e1b8c577247c74eebf3e438c1ac719d30c5c75217308b4a` |
| `stack/mac/LteMacEnb.h` | `f657f3a58dd40fe2d9c9ccaf7e6481eba9300a3acce4d084501f480d3332d2dd` |
| `stack/mac/LteMacUe.cc` | `5128f020a32e008a4dd25ff3f2461efffea211a7ebc0a972fb5642ff3b3d50ea` |
| `stack/mac/LteMacUe.h` | `5dcaaa61ab10158cde5a33eb04e7836e563595ee651e2465aad04354ac1d4823` |
| `stack/mac/LteMacUe.ned` | `d3383a0a65248728d470672cb9f464fe325f19f1ec388e3dba162a542e638a35` |
| `stack/mac/NrMacUe.cc` | `b4269352f0a85949767f0419ef659186a16661f055a4d5eb2f8100270381cd6f` |
| `stack/mac/NrMacUe.h` | `f39411d30df30e6a0062f3a2240f289d1b02ddedddcd9511198f34209270f30c` |
| `stack/mac/NrMacUe.ned` | `0985ae6279ccd220df644f68450166f0161c6d9ff949bcc3fdc80c671e9fc30d` |
| `stack/mac/buffer/harq/LteHarqBufferRx.cc` | `8bcc6f9c0cbb3a62e1112120ae6854baf559da4fb10eba3e3df367fc97e7e411` |
| `stack/mac/scheduler/NrSchedulerGnbUl.cc` | `ef79b8a5fa8271348253fab36fb30f27071dd2a5feb342aa8cd0daca8d038203` |
| `stack/phy/PhyBase.cc` | `df2ee2f8ea1fcd602beafa85f732e32fb6b5746f06f7ecc6fbbb376330478c47` |
| `stack/phy/PhyBase.h` | `620a1cbd653a90888a94b7bee1f29a7c2b3943fd22e69991f331c32218f1f7f1` |
| `stack/phy/channelmodel/ChannelModelBase.h` | `1ac2d27268ff51f0029712be4812d0fdab648546955939a940eea148210ebf19` |
| `stack/phy/channelmodel/DopplerPhase.h` | `563cab18bf7d3ee8172e0a3135b82ab30f84175f811e7205cc33fb381ed0b388` |
| `stack/phy/channelmodel/NtnChannelModel.cc` | `3d95581042409ea4fbd06cc3ad596bba461a2239a4f563d8951f033ad1b68a7c` |
| `stack/phy/channelmodel/NtnChannelModel.h` | `447d01d8d64bc390f424c4cf80187b2d8eb26bc06660dd7254f7ee925ef651c2` |
| `stack/phy/channelmodel/NtnChannelModel.ned` | `4c1bf4d5ccfcf3976835292cb283d3af3af2bede749fa2c950446a67189055da` |
| `stack/phy/channelmodel/StochasticChannelModel.cc` | `6c7d1257ad8803c01a982fea66493a796bf17378217021fb51278155357f22d2` |
| `stack/phy/channelmodel/StochasticChannelModel.h` | `7cd39a53258fdd05210d05b8d5e9cbab634c808a90269799d8f7c4a8ff4258c7` |
| `world/radio/LteChannelControl.cc` | `5230b360489382cc76cf74537db78c2377b55496fdc880d75c394755c77d603a` |
