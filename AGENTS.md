# Repository guidance

This repository contains Simu5G, an OMNeT++/INET simulation model. Follow the
user's requested scope and preserve existing working-tree changes. An audit is
read-only unless the user requests edits; a documentation update does not by
itself authorize fixing every issue described in the documentation.

## Build and verification

- Read `INSTALL.md`, the top-level `Makefile`, and the relevant test README
  before choosing build or test commands. Source the OMNeT++, INET, and Simu5G
  environments so `INET_ROOT`, `SIMU5G_ROOT`, and OMNeT++ tools are available.
- The top-level build regenerates makefiles and feature definitions. When the
  generated `src/Makefile` is current, an incremental build is
  `make -C src MODE=debug -j4`; use GNU make where the generated makefile
  requires it. Match INET and Simu5G library modes. Do not assume that a stale
  test executable or library represents current source.
- Selected unit tests can be run from `tests/unit` with
  `MODE=debug ./runtest NtnDopplerSpeed.test Tr38811PathLoss.test` after building
  dependencies. The wrapper requires `nproc`; use a supported local equivalent
  or explicit test generation/build commands if it is unavailable. Do not edit
  production code just to accommodate a local test-tool incompatibility.
- An `opp_test` executable loads `libsimu5g` by its install name, which in a
  copied tree can still name the repository's library. For a control build,
  load its library by path (`opp_run -l <tree>/src/simu5g`, as `bin/simu5g`
  and the fingerprint runner do) and confirm with `DYLD_PRINT_LIBRARIES=1`.
- Test generation and outputs belong in ignored work directories or temporary
  directories. For read-only reviews, put new outputs outside the repository.
- Distinguish formula tests, runtime smoke tests, control comparisons, and
  fingerprint verification. A fingerprint records reproducibility, not physical
  validity. Do not update expected fingerprints merely to make a failure pass.
  An intentional behavior change needs an explanation and a verified new run.
- Existing UMa/RMa tests have shown equal statistics-fingerprint differences
  for both the original channel and its NTN terrestrial counterpart in this
  environment. Report that condition explicitly; it is not evidence of an NTN
  terrestrial regression or of every stored fingerprint passing.

## NTN model ownership and references

- User guide: `doc/ntn-channel-model.md`.
- Detailed audit and improvement priorities: `doc/ntn-tr38811-audit.md`.
- Runnable examples: `simulations/ntn/omnetpp.ini` and its README.
- Stateless propagation formulas and tables:
  `src/simu5g/stack/phy/channelmodel/Tr38811PathLossModel.{h,cc}`.
- Link classification, state, gains, mobility and satellite Doppler:
  `src/simu5g/stack/phy/channelmodel/NtnChannelModel.{h,cc,ned}`.
- Shared RSRP/SINR, interference, Jakes fading and reception decisions:
  `StochasticChannelModel.{h,cc,ned}` in the same directory.
- Shared mobility reports, integrated displacement and reported travel:
  `NodeMotionRegistry.{h,cc}` in that directory. The registry is shared per
  simulation and keyed by module identity; do not replace it with independent
  listeners or speed estimates in each channel model.
- The reference is **3GPP TR 38.811 v15.4.0 (2020-09)**. Cite the exact
  section/table/equation. Do not silently substitute another revision, whose
  tables can differ. The supplied local reference is
  `/Users/grishanpradhan/Downloads/38811-f40.doc` (SHA-256
  `88fa9b28cc982a93affc40ec207bf17cfc25a83113c64ac2e3681532880620d6`).
  It contains embedded equations that plain-text extraction
  can omit. Do not mistake missing extracted equation text for missing source
  content.
- The satellite Doppler extension follows Pradhan and Dawadi, *Evaluation of
  integrated framework for terrestrial-LEO 5G networks with new radio dual
  connectivity*, Discover Networks 2:24 (2026), section 3.2.5, equations 13-14,
  DOI `10.1007/s44354-026-00039-w`. This is a separate modeling choice from
  TR 38.811's complete fast-fading treatment.

## NTN behavior to preserve and describe accurately

- This is a **large-scale TR 38.811-based model with shared Simu5G fading**.
  Do not call it the complete TR 38.811 system-level or link-level channel.
- A base-station `z` coordinate strictly above `satelliteAltitudeThreshold`
  selects NTN treatment. Ordinary terrestrial links delegate to the selected
  terrestrial propagation study; satellite Doppler must not replace their UE
  speed. Keep meaningful terrestrial control comparisons for shared changes.
- `ntnLos` controls satellite LOS independently of `dynamicLos`/`fixedLos`.
  Default LOS/SF/clutter lookups use the nearest reference elevation; optional
  linear interpolation is a compatibility extension.
- NTN LOS state and its redraw anchors are owned by the UE on the carrier,
  together with the normalized shadowing deviate/RNG. DL CQI and reception
  also share integrated Jakes phase. Regressions cover the former 34.3-dB
  discrepancy. The original terrestrial branch still has instance-local LOS;
  do not describe that inherited behavior as fixed by the NTN-only change.
- With `ntnGeometry="spherical"`, horizontal separation is a surface arc to the
  sub-platform point. Satellite Doppler uses the corresponding spherical
  slant-range rate, including changing height. For a constant-height great-circle
  pass over a fixed UE, horizontal mobility speed is surface/subpoint speed,
  with `v_surface = v_orbit * R / (R + h)`. Arbitrary 2D playground motion is
  only a local mapping and does not preserve a global surface-speed norm.
- Current `flat` and `flatElevationSphericalRange` modes use the paper's flat
  position/velocity projection for Doppler. The latter deliberately combines
  flat elevation, spherical range and flat Doppler for compatibility; do not
  claim that it is a physically consistent geometry or that its Doppler equals
  the derivative of its selected propagation range. Preserve this distinction
  unless the user requests a modeling change.
- Keep velocities as vectors when computing radial motion. The magnitude of
  UE speed alone cannot supply its line-of-sight component.
- Satellite gains are constant gains, not a Bessel beam/antenna model. NTN
  received-power/interference budgets read gains from the actual platform and
  UE. Propagation/state, fading, noise and cable parameters must agree between
  peers and are checked on first evaluation; gains are endpoint-specific.
- `motionSource="mobility"` (default, shared with terrestrial models) drives
  Jakes phase from the integral of reported horizontal UE velocity and shadowing
  from travel between reported positions. Velocities hold until the next
  report; turns between reports need adequate sampling. Arrival directions are
  fixed and horizontal, so vertical UE motion contributes no Jakes phase.
  `positionHistory` retains the earlier finite-difference speed (0/spike
  artifact) and reproduces the pre-motion-change working-tree fingerprints;
  it does not undo the other MAC/interference corrections or make every stored
  CI fingerprint pass. Default mode changes 61 moving-UE rows in the local
  comparison; background UEs keep the legacy path.
- NTN paper-Doppler and compatibility paths integrate sampled frequencies;
  the default motion path uses the reported-velocity integral described above.
  satelliteDoppler=false assumes a compensated common satellite shift and is
  the default. true retains the
  paper's radial-speed Jakes-spread option, not a residual-CFO receiver model.
  Adequate mobility/evaluation sampling remains necessary.
- `zenithAtmosphericAttenuation` is a frequency-dependent input, currently
  zero by default. TR 38.811 requires gas absorption for Ka satellite
  deployments. A warning is not an automatic P.676 calculation. A value such
  as 0.26 dB is not a universal Ka-band constant.
- Clear-sky rain/cloud omission and outdoor satellite terminals are legitimate
  baseline assumptions. Do not present them as mandatory missing fixes.
- The active PHY unicast and `LteChannelControl` broadcast paths use the carrier
  model's flight time. ntnPropagationDelay=true adds selected slant-range/c
  on NTN links; terrestrial links retain zero delay for compatibility. This
  uses positions at emission, with no feeder link or in-flight orbit solution.
  With flight time, multi-cell interference uses the interferers' emissions at
  their arrival times (overlap-weighted slot occupancy, each DL band mapped to
  the same carrier in the interfering cell and counted for its own slot, no
  symbol-level model). Histories are also used at zero delay when numerologies
  differ, so shorter MAC TTIs do not erase longer-slot occupancy. Retention
  is finite: Binder.interferenceHistoryMaxDelay=-1s derives a bound from
  declared future mobility regions; potentially delayed links without finite
  bounds require an explicit nonnegative maximum at initialization. Every
  actual delay is checked. A stationary terrestrial base station retains no
  flight history merely because its model is NtnChannelModel. Ordinary
  mixed-numerology terrestrial history remains 3 ms. Dynamic platforms need
  an explicit startup reservation if automatic initialization found no
  potential delayed link; a late unreserved activation is rejected.
  Single-numerology zero-delay links retain the slot-relative compatibility
  path. Synthesized CQI and protocol timing still require
  assessment before claiming calibrated NTN latency/TCP behavior.
- The NR UE MAC aligns its slot ticks to the received downlink
  (`slotAlignment`): UE-local, not TS 38.213 timing advance or K_offset, off
  for `NrMacUeD2D` and not applied to the LTE leg. Both ends of a link must
  have equal `harqProcesses` (checked); the NTN examples use 32 and a 10 ms
  `periodicBsrTimer` on the UE's NR leg, whose MAC default (0s, infinity) is
  unchanged. The UL guard against building PDUs with no free H-ARQ process
  intentionally changes three terrestrial fingerprints (MultiCarrier-CBR-UL,
  SingleCarrier-CBR-UL, UrbanNetwork). In the pre-motion-change compatibility
  controls, the released-link UE MAC reset in
  `LteMacUe::deleteQueues` changes FileTransfer-DL_UL; MultiCell-CBR-UL changes
  only with both that reset and the UL scheduler no-free-process guard (selective
  controls; not the emission-window interference, inactive at u=0). Compare shared changes, including the UMa/RMa rows, against a
  local `main` build, not only the stored CSV.
- Floating-point contraction changes some local fingerprints. The inference
  that stored CI values used no contraction comes from local comparisons;
  verify the actual CI compiler/platform rather than treating that inference
  as an explanation for every mismatch. A debug build with
  `CFLAGS_EXTRA=-ffp-contract=off` in a scratch copy is a comparison control,
  not a replacement for CI recording. Default-motion LeoPass also needs its
  intentional trajectory change recorded in the supported CI environment.
- Initial cell selection directly scans Binder candidates; received beacons
  and ongoing handover measurements are additionally limited by channel-control
  neighbor range. Do not conflate these paths.
- Cell coverage is the optional hard cutoffs of `NtnChannelModel`:
  `terrestrialMaxDistance` (ground, 3D distance), `maxSatelliteSlantDistance`
  and `minElevationAngle` (platform). All are step cutoffs to 999 dB in both
  directions, off by default except the 10-degree elevation, with no radius
  parameter in metres; the platform footprint is the tighter of its two limits
  (`Tr38811PathLossModel::isCovered`, one predicate for attenuation and scan).
  The initial `dynamicCellAssociation` scan skips cells for which
  `ChannelModelBase::isInCoverage` is false, and a UE out of all of them starts
  `NODEID_NONE` (attaches later only through beacons, so with
  `enableHandover`). Everything that took the configured cell from the Binder at
  an earlier init stage must be told: `ConnectionControlUe` sets the
  `BearerManagement` ledger and the feedback generator to the detached state, as
  a detachment does (without it, the first uplink packet stopped the run and the
  generator kept sending). A UE with an RNI stats collector cannot attach from
  nowhere (`Binder::moveUeCollector`, also on HEAD), and a dual-connectivity UE
  whose NR leg is the `Ip2Nic` anchor is not covered. UE and base station must agree on all three values, the
  ground one included (checked on first evaluation). A base station without
  `NtnChannelModel` has nothing to agree with. Do not describe the 1.3.0
  defaults (5 km, 600.52 km) as present, and do not call a cutoff a beam or
  antenna pattern. The scan's declaration-order/NaN dependence is separate and
  still open.
- Base stations send one handover beacon per configured carrier at each
  beacon interval. UEs retain the same-technology and primary-carrier filters;
  a UE configured for only one frequency can therefore measure either a
  terrestrial or satellite cell on that frequency even when it is the cell's
  secondary CC. Each beacon uses its carrier model's flight time. The sender
  is `PhyEnb.{cc,h,ned}`: preserve primary-first emission and the existing
  zero-argument virtual beacon factory when constructing additional beacons,
  so subclass metadata and single-carrier behavior remain consistent.
  `CarrierGroups` in `simulations/ntn/omnetpp.ini` demonstrates the mapping:
  each single-carrier NR UE uses `numNrCarriers=1`, and its local
  `nrChannelModel[0]` may reference either global carrier descriptor. Both
  target gNBs must configure that frequency. Keep a single-carrier control
  and `MultiCarrierBeacons.test`; record `NODEID_NONE` transitions in handover
  assertions so detach/reattach cannot masquerade as direct handover.
  Carrier groups alone do not implement complete RAN slice admission,
  scheduling isolation or latency guarantees.
- Connected-mode handover uses the shared `HandoverMeasurements.h` policy
  through `ConnectionControlUe`. The input is band-averaged beacon SINR in dB;
  initial dynamic selection uses RSRP and must not seed that SINR cache. Keep
  measurements, reception timestamps and entry/leave state per cell on each
  UE leg's primary carrier. Never overwrite a neighbour's value with the
  serving cell's value, or apply hysteresis again when ranking neighbours.
- `handoverHysteresis` defaults to 1 dB (0..15 dB, half-dB steps), independent
  of measurement sign. `handoverA3Offset` defaults to zero and is a separate
  deliberate signed bias. `handoverTimeToTrigger` and
  `handoverFilterCoefficient` default to zero; `handoverMeasurementMaxAge`
  defaults to 2 s and must exceed beacon spacing plus delay variation. The
  policy follows TS 38.331 v17.0.0 sections 5.5.3.2, 5.5.4.1, 5.5.4.4 and its
  Hysteresis IE, with the LTE analogue in TS 36.331 v17.4.0 section 5.5.4.4.
  Describe it as A3-inspired on Simu5G SINR, not full reference-signal/RRC
  conformance. Arbitrary nonnegative TTT durations are a simulation extension.
- Normal automatic handover requires a fresh serving sample and current
  entry eligibility even for an already active event. Rank qualified cells
  by their own filtered values, use deterministic cell-ID ties, and revalidate
  before reporting after a pending/deferred decision. Entry and leave each
  have per-neighbour persistence. Expiry must run without another beacon;
  absence of a fresh serving sample blocks comparison, not a new RLF detector.
  The 10-us decision/DC coordination delay is not TTT and cannot guarantee
  collecting terrestrial and satellite beacons from one emission epoch.
- Measured loss below `minRssi`, attachment while detached and forced DC
  detachment have separate lifecycle rules. Preserve forced detachment across
  ordinary beacon updates, and use `Enter_Method` in cross-module mutating
  entry points: canceling a scheduled timer in the caller's module context
  can transfer ownership and break a later schedule. Network commands retain
  their authority; automatic strongest-cell selection is model policy.
- `hysteresisFactor` is deprecated: -1 is unused and legacy 0 aliases a zero
  dB margin. Other values fail initialization with migration guidance; do not
  silently translate a nonzero signal divisor into a fixed margin. Examples
  use `handoverHysteresis=0dB` where zero margin is intentional. Rebuild RRC
  subclasses/probes against the new controller layout and virtual interface.
- Carriers of one cell may have different widths (`numBands`). A feedback
  report has one CQI per band of its own carrier: `LteFeedbackComputationRealistic`
  takes the count from the SINR vector it is given, and `LteAmc` and
  `D2dAmcHelper` size each carrier's feedback histories with
  `getCarrierNumBands(f)`. `CellInfo`'s primary carrier is the lowest
  frequency, not necessarily the one the PHY lists first, and
  `LteAmc::getSystemNumBands()` is the primary width only: do not use it to
  size per-carrier structures. A per-band report whose length differs from its
  carrier's is an error, not truncated. `UnequalCarrierWidthCqi.test` covers a
  6/12 and a 12/6-band cell; it checks the CQI/AMC bookkeeping, not other
  possible width assumptions of the schedulers.
- The unequal-width correction changes the constructor and layout of
  `LteFeedbackComputationRealistic`. Rebuild external probes/plugins against
  the current headers and library before using them as verification evidence.
- Foreground RAC scheduling (`LteSchedulerEnbUl::racschedule`, inherited by
  the NR scheduler) must preserve the caller's common band mask and apply each
  UE's AMC eligibility to a fresh working copy. Keep actual occupancy in the
  shared allocator; do not reset resources between users. A null common mask
  must also create fresh storage per UE without retaining a loop-local pointer.
  This corrects accidental intersections between different UEs' eligibility;
  it does not permit a UE to use unsupported carriers or reserved bands.
  `RacBandIsolationLte.test`, `RacBandIsolationNr.test` and
  `lib/RacBandIsolation.h` check both RATs.
- **Background UEs are excluded from the current study by the user's explicit
  instruction.** Record known background-only gaps separately; do not expand
  the implementation to fix them without a new user request. Background-cell
  interference is a separate optional feature and must be assessed if enabled.

## Review and documentation discipline

- Review the current working tree, not just HEAD or an earlier conversation.
  Preserve user changes and distinguish fixed findings from remaining ones.
- Separate correct arithmetic, missing baseline components, optional omitted
  detail, inherited simulator limitations, compatibility modes, and untested
  assumptions. A paper-faithful extension need not be a complete 3GPP model.
- For new geometry work, compare against independent range calculations and
  numerical derivatives, including zenith, vertical motion, equal velocities,
  tangential motion and cancellation. Avoid copying implementation derivatives
  verbatim into the reference calculation.
- Do not infer statistical/channel calibration from a single demonstration or
  from passing scalar arithmetic tests. State exactly what was exercised.
- Update the guide, audit status, example comments and relevant test expectations
  when an authorized change alters the documented behavior. Do not claim a
  shortcoming was fixed merely because it was documented.

## Verification snapshot and commit discipline

- The read-only debug review on **2026-10-31** verified a current library,
  **20 passing unit tests**, **43 passing module tests** and one expected
  failure (`TwoSessionsPerUe`, unfinished simultaneous PDU-session support).
  All **226** fingerprint configurations completed without runtime errors;
  **12 matched** their stored values and **214 differed**. Completion is not
  fingerprint acceptance. Recheck these dated results after source changes.
- Original/NTN-terrestrial UMa and RMa pairs were equal in all ingredients in
  both motion modes. Six compatibility controls (those four rows and the two
  NTN examples) reproduced their pre-motion-change local fingerprints. With
  the default, LeoPass differs from its stored row; do not describe both NTN
  examples as passing the stored baselines under the current defaults.
- Earlier audit tables describe pre-motion-change behavior. In the current
  `MultiCell-CBR-UL`, `u=2`, 10-s local control, default `mobility` produced
  21.33 ms mean application delay and 0.1111 mean UL H-ARQ error, versus
  13.13 ms and 0.0526 with `positionHistory`. These are scenario measurements,
  not calibration targets or evidence that one mode is physically calibrated.
- Commit required new sources with their users, especially `DopplerPhase.h`
  and `NodeMotionRegistry.{h,cc}`, together with regression fixtures/checkers.
  A full working-tree build can conceal dependencies missing from the index.
  Exclude generated makefiles, generated message files, binaries, results and
  scratch outputs. Preserve existing staged and working-tree changes.
- The audit's October 29 SHA-256 table is historical. A completed commit's
  Git tree identifies its source snapshot; do not relabel old hashes as
  current or claim CI baselines/calibration were completed by committing.
- After the unequal-carrier-width CQI correction (2026-11-01, debug): 20 unit
  and 45 module tests pass (plus the one expected `TwoSessionsPerUe` failure);
  all 226 fingerprint rows completed and are identical to a control with the
  nine changed source files restored from pre-fix commit `dc25d5b`. This is not
  stored-CSV acceptance. The 12/6-band UL run on `test_multiCarrier` aborts on
  the unfixed code and completes on the fixed code.
- An independent 2026-11-01 debug recheck passed `UnequalCarrierWidthCqi`
  (72 CQIs and allowed-band mappings). A freshly rebuilt PHY observer verified
  actual UL/DL report widths during six 3-s application runs: 6/12 and 12/6
  bands in both directions, plus 6/6 and 12/12 DL controls. All completed with
  application delivery and correct widths. This recheck did not repeat the
  full suites or exercise unequal-width D2D and every scheduler variant.
- After the per-carrier beacon feature, the **2026-11-01** debug verification
  passed **44 module tests** with the same one expected failure. The new
  regression includes actual ground/satellite/ground handovers without an
  intermediate detached state, separate 2/5-GHz UE groups, primary filtering
  for a dual-carrier UE and CBR delivery in every stable serving phase. Its
  preserved pre-feature library control fails on the missing secondary beacon.
  All 44 selected fingerprint controls completed: 42 matched the pre-feature
  local values, and two multi-carrier rows changed only event ingredients
  (packet/statistics ingredients equal). This is not a new full-suite or CI
  baseline acceptance result; see tests/fingerprint/README.

- After the handover policy correction (**2026-11-01**, debug), 21 unit tests
  pass, including 48 measurement-policy checks, and 51 module tests pass with
  the existing `TwoSessionsPerUe` expected failure. `HandoverNegativeSinr`
  uses the actual channel at -5/-5.3 dB and fails against the preserved
  pre-change library by handing to the weaker cell at 0.05001 s.
  `HandoverDecisions` exercises eight controlled-measurement cases;
  `HandoverForcedDetachment` exercises timer ownership and reattachment;
  invalid-margin/legacy-factor tests exercise startup rejection, and
  `HandoverLegacyZero` checks the supported zero-margin alias.
- The strengthened `MultiCarrierBeacons` regression anchors CBR delivery to
  actual completed serving phases (after 100 ms settling), and passes both
  its zero-margin control and a 1-dB/80-ms/k=4 run. The latter completes
  ground/satellite/ground for all three UEs, with delayed beacons and own-
  carrier filtering. `CarrierGroups` completes 22 s: each UE has serving
  sequence 1/2, at 5.05001 s for 2 GHz and 3.05001 s for 5 GHz, with
  109900/109900/109900/109800 received application bytes. Cached asynchronous
  measurements change these times from the earlier 5.052/3.052-s snapshot.
- The final handover fingerprint sweep attempted all 226 rows: 225 completed,
  203 equal the pre-change `0f020dc` control, and 22 differ. Of the completed
  rows, 12 match stored values and 213 differ; expected CSVs are unchanged.
  Original/NTN-terrestrial UMa/RMa pairs remain equal. `FileTransfer-D2D`
  now exposes an existing H-ARQ busy-process failure at 5.143 s with the new
  handover timing. The preserved pre-change library with its default divisor
  completes that row, but with `hysteresisFactor=0` fails with the same error
  at the same time. This is a remaining runtime limitation, not a passing
  fingerprint or a D2D fix. Report its changed exposure explicitly. These
  runs do not establish release-mode verification or calibrated mobility.

- After the foreground RAC band-mask correction (**2026-11-01**, debug),
  21 unit tests and 53 module tests pass, plus the existing `TwoSessionsPerUe`
  expected failure. Two new regressions cover 12 allocation examples each:
  disjoint/overlapping profiles in both orders, common exclusions, an
  ineligible first UE, identical profiles, genuine exhaustion, all-reserved
  resources, null input, pre-existing occupancy and CQI-zero fallback. They
  check unchanged common masks, valid per-UE grants and no double allocation;
  both fail against the preserved `cbd2d05` library. These are controlled
  scheduler examples after real RRC/AMC initialization, not PRACH conformance.
- Actual two-UE RAC/CBR controls with controlled channel SINR remove the
  previous 22-ms avoidable wait: both ground UEs receive two RBs at 52 ms;
  both 600-km NTN UEs receive them at 54 ms rather than B waiting until 76 ms.
  The latter retains measured 2.001379568-ms flight time and delivers
  18000/18000 application bytes in 0.3 s (pre-fix 18000/16000). These are
  scenario controls, not calibrated access-latency targets.
- The RAC follow-up attempted all 226 fingerprint rows: 225 complete, 212
  reproduce the preserved `cbd2d05` results and 13 differ. Twelve completed
  rows match stored CSV values and 213 differ. Original/NTN-terrestrial UMa
  and RMa pairs and both NTN example rows are unchanged. The existing
  `FileTransfer-D2D` H-ARQ error still occurs at 5.143 s; there are no new
  runtime failures. Expected CSVs are unchanged. Background UE and unrelated
  retransmission-mask paths were not expanded or validated by this fix.

- After the cell-coverage cutoff change (**2026-11-02**, debug), 22 unit tests
  (including `NtnCoverage`, 145 closed-form boundary checks) and 55 module tests
  pass, plus the existing `TwoSessionsPerUe` expected failure. `NtnCoverage`
  (ground and satellite UEs entering and leaving, attach/detach compared with
  closed-form crossing times, CBR in both directions only while attached, no
  feedback while detached) and
  `NtnCoverageMismatch` fail against a HEAD (`35bd971`) control built in a
  scratch copy and loaded by path: the ground entering UE shows cell, none, cell
  instead of none, cell, and the mismatch run completes instead of stopping. All
  226 fingerprint rows give the same results as that control (225 identical
  completed rows; `FileTransfer-D2D` stops identically with its existing H-ARQ
  error at 5.143 s); 12 completed rows match stored values and 213 differ as
  before, and expected CSVs are unchanged (a count of matching rows over the
  CSVs is 13 because the aborted row keeps its stored value). A review of the
  change found that a UE detached at initialization left the ledger and feedback
  generator at the configured cell (uplink stop, 220 generator events); fixed and
  checked by equivalence with a UE configured without a serving node (identical
  four-ingredient fingerprints, 12 s, CBR-UL/DL and both declaration orders, and
  four dual-connectivity configurations). `SatelliteLink`, `LeoPass` and
  `CarrierGroups` are bit-identical to HEAD over their full length. The final
  tree was rerun: 22 unit, 55 module, 226 fingerprint rows equal to the HEAD
  control. Fingerprints recorded before the
  handover and RAC commits differ in 33 rows and are not a valid control for
  this tree; use a control built at the current HEAD. The satellite
  end-to-end case exercises the slant-range cutoff only; background UEs were
  not examined. This is not calibrated coverage or capacity.
