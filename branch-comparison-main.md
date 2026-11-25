# Simu5G `ntn-channel-model` compared with `main`

## Summary

The branch adds a mixed terrestrial and non-terrestrial network (NTN) channel model, with satellite service-link flight time, coverage limits and runnable LEO examples. It also changes shared LTE/NR code for mobility-driven fading, interference timing, handover, CQI, scheduling and H-ARQ. The newest commit changes the terrestrial links evaluated by `NtnChannelModel`: ground cells now have independent link realizations, and both ends of an identified ground link share its large-scale state. As a result, the older UMa/RMa equivalence with the plain terrestrial channel model no longer holds.

| Comparison | Snapshot |
| --- | --- |
| Local `main` and merge base | `d9fd8321db6d5f9ac7672e9c6b60d206c21e9976` (`default Simu5G v1.8.0`) |
| Current `ntn-channel-model` | `9db4ff581c0215ebf486fc3e5925625556b45a2d` (2026-11-15) |
| Divergence | 19 commits on the branch, 0 commits unique to local `main` |
| Tracked diff | 154 files, 87 added and 67 modified, 16,905 insertions and 260 deletions |
| Working tree before this report | No staged or unstaged tracked changes. The existing untracked `summary.md` is a historical conversation checkpoint and was preserved. |
| Verification for this report | Read-only comparison of Git history, source, configuration, tests and repository records on 2026-11-25. `git diff --check main HEAD` passed. Simulation results below are dated records from the branch. This review did not rebuild or rerun the suites. |

Of the 154 changed paths, 68 are under `src`, 77 under `tests`, four under `simulations`, three under `doc`, and two are root Markdown files. The [complete file inventory](#complete-file-inventory) records the status and line counts of each path.

## Channel model and radio transmission

### Satellite propagation and geometry

- `NtnChannelModel` selects satellite treatment when the base-station `z` coordinate is **strictly above** `satelliteAltitudeThreshold` (default 100 km). For ground links it uses the selected terrestrial propagation study, with TR 38.901 as the NTN module's terrestrial default. `eNodeB.mobility` now accepts an `IMobility` implementation, with `StationaryMobility` as its default, so an eNB/gNB can represent a moving platform. [Channel model NED](src/simu5g/stack/phy/channelmodel/NtnChannelModel.ned) · [Base-station NED](src/simu5g/nodes/eNodeB.ned)
- The new `Tr38811PathLossModel` implements the large-scale terms from **3GPP TR 38.811 v15.4.0 (2020-09)**. It uses free-space loss and slant range from equations 6.6-2 and 6.6-3, LOS probability from table 6.6.1-1, elevation-dependent clutter and shadowing standard deviations from tables 6.6.2-1 through 6.6.2-3, gas absorption from equation 6.6-8, and scintillation from section 6.6.6. It provides DenseUrban, Urban, Suburban and Rural scenarios and S/Ka table selection. The default lookup is the nearest reference elevation, with linear interpolation available as a compatibility setting. `ntnLos` defaults to `los` and can select `dynamic` or `nlos` independently of terrestrial `dynamicLos`/`fixedLos`. [Formula implementation](src/simu5g/stack/phy/channelmodel/Tr38811PathLossModel.cc) · [Model guide](doc/ntn-channel-model.md#large-scale-attenuation-and-gains)
- `ntnGeometry="spherical"` is the default. It interprets horizontal separation as surface arc length and derives Doppler from the corresponding slant-range rate, including changing platform/UE height. For a constant-height great-circle pass over a fixed terminal, the mobility speed is the subpoint speed `v_orbit × R/(R+h)`. `flat` uses Cartesian geometry. `flatElevationSphericalRange` deliberately combines flat elevation, spherical propagation range and flat Doppler. Both flat modes use the position/velocity projection associated with Pradhan and Dawadi, section 3.2.5, equations 13–14, DOI `10.1007/s44354-026-00039-w`. [Geometry and speed conventions](doc/ntn-channel-model.md#geometry-and-the-meaning-of-mobility-speed) · [Doppler implementation](src/simu5g/stack/phy/channelmodel/NtnChannelModel.cc)
- Effective satellite and terminal gains come from the actual endpoints for data, CQI and interference link budgets. They are constant gains with module defaults of 25 dBi and 5 dBi, respectively. An elevated platform must use `NtnChannelModel` on the relevant carrier and `txDirection="OMNI"`. The model checks identified peers' shared link parameters and carrier bandwidth/numerology when it first evaluates the link. Gain values may legitimately differ by endpoint. [Link validation and gains](src/simu5g/stack/phy/channelmodel/NtnChannelModel.cc)
- Automatic band selection uses the S tables below 6 GHz and the Ka tables at or above 6 GHz. The ionospheric scintillation term applies below 6 GHz only when enabled for the equatorial region and when platform height is at least 100 km, independently of the configurable NTN classification threshold. The tropospheric term applies above 6 GHz when scintillation is enabled. Ka configurations with zero `zenithAtmosphericAttenuation` produce a warning. Atmospheric attenuation is frequency dependent and remains a user input. [Band and scintillation implementation](src/simu5g/stack/phy/channelmodel/Tr38811PathLossModel.cc) · [Atmosphere and scintillation](doc/ntn-channel-model.md#atmospheric-and-scintillation-settings)

### Channel state, Doppler and terrestrial effects

- On identified NTN links, the UE's per-carrier model owns the per-UE/platform LOS state and its position/elevation redraw anchors, plus the normalized shadowing deviate and RNG. DL reception and synthesized CQI share the relevant Jakes fading state and integrated phase. The correction addresses the earlier 34.3 dB LOS discrepancy between evaluators. Coordinate-only calls without UE identity retain local state. [NTN state implementation](src/simu5g/stack/phy/channelmodel/NtnChannelModel.cc) · [Correction audit](doc/ntn-tr38811-audit.md)
- Shared `StochasticChannelModel` now defaults to `motionSource="mobility"`. The per-simulation `NodeMotionRegistry` integrates reported horizontal UE velocity for Jakes phase and tracks travel between reported positions for shadowing. The older finite-difference motion is available with `motionSource="positionHistory"`. The legacy path remains in use for background UEs. Velocity holds between reports, and horizontal Jakes arrival directions exclude vertical motion. [Shared channel implementation](src/simu5g/stack/phy/channelmodel/StochasticChannelModel.cc) · [Motion registry](src/simu5g/stack/phy/channelmodel/NodeMotionRegistry.cc)
- `satelliteDoppler=false` is the current default and assumes compensation of the common satellite shift. When enabled, the paper-style option uses relative radial speed to drive Jakes spread and accumulates sampled frequency over time. The option models fading, with no residual carrier-frequency-offset receiver. The flat compatibility geometry's spread can differ from the derivative of its propagation range. [Doppler settings](src/simu5g/stack/phy/channelmodel/NtnChannelModel.ned) · [Phase integration](src/simu5g/stack/phy/channelmodel/DopplerPhase.h)
- At `9db4ff5`, known terrestrial links handled by `NtnChannelModel` also have per-UE/base-station large-scale state owned by the UE. The same realization serves DL CQI, DL reception and beacons, UL, and applicable interference evaluation. Different ground cells of one UE have independent state by default. Jakes state uses the same link identity, with DL state at the UE and UL state at the base station. The ordinary non-spatial branch checks 16 large-scale parameters on the base-station evaluation path. Unknown-identity and unsupported-peer cases can fall back to the base model's state. The plain `StochasticChannelModel` retains its instance-local LOS behavior. [Ground link implementation](src/simu5g/stack/phy/channelmodel/NtnChannelModel.cc) · [Commit `9db4ff5`](#commit-by-commit-history)
- `spatialConsistency=true` optionally makes LOS and normalized shadowing deviates repeatable by seed set, base station, and a square of side `correlationDistance`, with an additional elevation bin for NTN. UEs in the same square share the deviates, while LOS also uses each link's actual distance/elevation probability. The field is independent of evaluation order and draws nothing from the OMNeT++ RNG streams. Values may jump at square boundaries, and fast fading remains per UE. The switch defaults to `false`. [Parameter semantics](src/simu5g/stack/phy/channelmodel/NtnChannelModel.ned) · [Spatial implementation](src/simu5g/stack/phy/channelmodel/NtnChannelModel.cc)

### Coverage, flight time and interference

- `NtnChannelModel` applies 999 dB attenuation beyond the optional terrestrial 3D range limit, beyond the optional satellite slant-range limit, or below the satellite elevation limit. `terrestrialMaxDistance` and `maxSatelliteSlantDistance` default to `-1m` (disabled), and `minElevationAngle` defaults to `10deg`. Dynamic initial cell selection skips candidates outside the same coverage predicate. If every eligible candidate is out of coverage, the UE starts detached and the Binder, bearer ledger and feedback generator reflect that state. Later over-the-air attachment requires handover beacons and `enableHandover`. The startup scan enumerates Binder candidates, while ongoing beacon discovery also depends on `LteChannelControl` neighbor range. [Coverage guide](doc/ntn-channel-model.md#coverage-of-the-cells) · [Initial candidate scan](src/simu5g/stack/phy/PhyUe.cc) · [UE attachment state](src/simu5g/stack/rrc/ConnectionControlUe.cc)
- Active PHY unicast and `LteChannelControl` broadcast delivery ask the transmitting carrier model for propagation delay. With `ntnPropagationDelay=true` (default), satellite data, feedback and beacons gain `slantRange/c`, computed from endpoint positions at emission. The ordinary terrestrial path keeps zero flight time. At 600 km overhead, the one-way delay is roughly 2 ms. [Unicast implementation](src/simu5g/stack/phy/PhyBase.cc) · [Broadcast implementation](src/simu5g/world/radio/LteChannelControl.cc) · [Radio range and delay](doc/ntn-channel-model.md#radio-range-and-propagation-delay)
- Foreground multi-cell interference uses time-aligned emission histories when flight time is present or numerologies differ. It weights occupied bands by the overlap of the arriving emission and the evaluated reception, maps DL bands to the **same carrier frequency** at each interfering cell, and counts longer-slot allocations only once. A single-numerology, zero-delay network keeps slot-relative lookups. `CellInfo::getCellwiseBand` also rejects a carrier-local index equal to its band count. [Interference implementation](src/simu5g/stack/phy/channelmodel/StochasticChannelModel.cc) · [DL slot history](src/simu5g/stack/mac/LteMacEnb.cc) · [Band mapping](src/simu5g/common/cellInfo/CellInfo.cc)
- `Binder.interferenceHistoryMaxDelay=-1s` derives a finite reservation from declared future mobility bounds where delayed links are possible. An explicit nonnegative bound handles unbounded mobility or a delayed link that may appear after startup. Actual delays are checked against the reservation. The retention horizon is `2 × maximumDelay + 3 ms`, with 3 ms for ordinary zero-delay mixed numerologies and no unnecessary flight history for stationary ground-only cases. [Binder parameter](src/simu5g/common/binder/Binder.ned) · [History implementation](src/simu5g/common/binder/Binder.cc)

## Handover, carrier aggregation and the MAC

### Handover and carrier feedback

- Base stations now advertise every configured carrier on each beacon interval. The primary beacon is emitted first and the existing virtual factory supplies metadata for all carriers. Each beacon uses that carrier's flight time. UEs still filter by technology and their primary carrier, so a single-carrier UE can discover a cell advertising its frequency on a secondary component carrier. [Beacon implementation](src/simu5g/stack/phy/PhyEnb.cc) · [Carrier groups example](simulations/ntn/README.md#carriergroups)
- Connected-mode handover uses an A3-inspired policy on per-cell, band-averaged beacon SINR. It records separate serving and neighbor samples with timestamps, qualifies each neighbor with a fixed dB hysteresis and optional signed offset, supports filtering and entry/leave time-to-trigger, and expires stale measurements even without a new beacon. A fresh serving sample is required for ordinary comparison. Qualified cells are ranked by their own filtered values, with deterministic cell-ID ties and revalidation before reporting. Initial attachment uses RSRP without seeding the SINR cache. Measured loss, attachment from detached state, forced dual-connectivity detachment, and network-directed commands retain distinct paths. [Measurement policy](src/simu5g/stack/rrc/HandoverMeasurements.h) · [Controller](src/simu5g/stack/rrc/ConnectionControlUe.cc)
- `handoverReport` and `handoverStart` add count/vector observations alongside `servingCell`. The report records a UE's proposed cell, including reports declined by network policy. The start records the commanded target or `NODEID_NONE` for detachment, and also covers attachment. `handoverDelta` makes the positive decision re-evaluation delay configurable, with a 10 µs default. It is separate from time-to-trigger and execution latency. The default is shorter than a typical delayed satellite beacon's flight time, so a comparison can use fresh samples received from different beacon rounds. [Handover NED](src/simu5g/stack/rrc/ConnectionControlUe.ned) · [Handover implementation](src/simu5g/stack/rrc/ConnectionControlUe.cc)
- Group handover is opt-in via `handoverLeader`, a path to another UE's controller. A follower starts on the leader's cell, uses the same LTE/NR technology and follows a leader that is itself independent. It skips individual beacon decisions. When the leader initiates handover, attachment or detachment, followers initiate the corresponding step at the same simulation time. Inter-cell follower moves are prepared and commanded by the follower's serving cell, with no synthetic follower measurement report. [UE group synchronization](src/simu5g/stack/rrc/ConnectionControlUe.cc) · [Base-station preparation](src/simu5g/stack/rrc/ConnectionControlEnb.cc)
- CQI generation uses the input SINR vector's length, and `LteAmc` and `D2dAmcHelper` size their feedback histories to the specific carrier. A per-band CQI report with the wrong width is rejected. This supports both 6/12 and 12/6 band layouts. `CellInfo`'s primary carrier is the lowest frequency, so `getSystemNumBands()` describes only that carrier's width. [CQI generation](src/simu5g/stack/phy/feedback/LteFeedbackComputationRealistic.cc) · [AMC](src/simu5g/stack/mac/amc/LteAmc.cc) · [Width regression](tests/module/UnequalCarrierWidthCqi.test)

### MAC timing, H-ARQ and scheduling

| Area | Change from `main` |
| --- | --- |
| NR slot timing | `NrMacUe` shifts its own ticks to track the downlink flight time plus `slotAlignmentGuard` (10 µs by default). It checks for late arrivals and advises an H-ARQ process count of roughly `6 + floor(2d/slot)` for one saturated link. `slotAlignment` defaults to on for ordinary NR UEs. It does not apply to the LTE leg or `NrMacUeD2D`. [NR UE MAC](src/simu5g/stack/mac/NrMacUe.cc) |
| Per-link H-ARQ counts | At a base station, `harqProcesses` sets the count used by its links. At a UE, it sets the maximum supported. Ordinary LTE/NR links use the cell's count in both directions, and the UE's UL process counter follows the serving cell after handover. A cell above the UE's limit fails at H-ARQ buffer creation. D2D-capable links retain the equal-count rule. Receive buffers check process ID bounds. [Process count selection](src/simu5g/stack/mac/LteMacBase.cc) · [16/32/16 handover regression](tests/module/HarqLinkCountHandover.test) |
| No free H-ARQ process | UE UL PDU construction leaves the SDU/BSR queued when no process is available. The NR gNB avoids granting new UL data when its receive processes are occupied. The DL scheduler likewise declines new transmissions when all transmit processes are busy. This avoids discarding freshly carved RLC data, which matters under sustained load and long flight times. [UE UL guard](src/simu5g/stack/mac/LteMacUe.cc) · [NR UL scheduler](src/simu5g/stack/mac/scheduler/NrSchedulerGnbUl.cc) · [DL scheduler](src/simu5g/stack/mac/scheduler/LteSchedulerEnbDl.cc) |
| Uplink access and handover cleanup | The optional `periodicBsrTimer` can refresh queued UL backlog during service. Its default `0s` disables it and the NTN examples set 10 ms on the NR leg. MAC teardown clears old grants, RAC/BSR state and counters, ignores responses from a released cell, and removes departed UEs from gNB RAC/scheduler state. [UE MAC](src/simu5g/stack/mac/LteMacUe.cc) · [Base-station MAC](src/simu5g/stack/mac/LteMacEnb.cc) |
| Foreground RAC band eligibility | Each UE's AMC eligibility is applied to a fresh copy of the caller's common band mask, including a fresh working mask when the caller passes none. The allocator retains actual occupancy. One UE's restrictions no longer shrink the next UE's eligible bands. [UL scheduler](src/simu5g/stack/mac/scheduler/LteSchedulerEnbUl.cc) · [LTE and NR RAC checks](tests/module/lib/RacBandIsolation.h) |
| Downlink retransmissions | The scheduler intersects the caller's band mask with the UE's usable bands for each retransmission and applies allocations to the actual assigned bands. This prevents a secondary-carrier retransmission from using a different carrier's band or being selected with no resources. [DL scheduler](src/simu5g/stack/mac/scheduler/LteSchedulerEnbDl.cc) · [Retransmission regression](tests/module/DlRtxBandMask.test) |
| NR downlink SI/SO framing | The scheduler budgets one MAC header plus the RLC header of each SDU or segment, including the head SDU's continuation state. The gNB skips RLC requests when a tiny grant planned zero SDUs and adjusts its expected response count when the RLC returns an empty PDU. This prevents unconsumed RLC segments or missing responses from shifting the next grant's queue accounting. [Grant sizing](src/simu5g/stack/mac/scheduler/LteSchedulerEnb.cc) · [Small-grant handling](src/simu5g/stack/mac/LteMacEnb.cc) |
| Overloaded DL performance | SI/SO demand uses virtual-buffer occupancy, the SDU count and the head segment state in constant time. `NrAmc` reads `UserTxParams` by const reference on hot paths, avoiding repeated copies of its sets. [Scheduler](src/simu5g/stack/mac/scheduler/LteSchedulerEnb.cc) · [NR AMC](src/simu5g/stack/mac/amc/NrAmc.cc) |

### Optional per-carrier downlink statistics

Set the base-station MAC's `servedBlocksDlPerCarrierInterval` above its `0s` default to record these statistics with a `_<frequency in MHz>MHz` suffix. [MAC NED](src/simu5g/stack/mac/LteMacEnb.ned) · [Scheduler accounting](src/simu5g/stack/mac/scheduler/LteSchedulerEnb.cc)

| Metric family | Statistics |
| --- | --- |
| Resource use | `servedBlocksDl`, averaged over MAC ticks. With mixed numerologies, longer-slot carriers have fewer scheduling opportunities per tick. |
| Load and backlog | `dlConnectedUes`, `dlActiveUes`, `dlBacklogBytes`, sampled over the interval. Backlog also records a maximum. |
| Offered and delivered | `dlOfferedBytes` (PDCP input to the DL buffers) and `dlAckedBytes` (ACKed MAC PDU bytes including RLC/MAC headers), summed over the interval. |
| Loss and release | `dlHarqDropBytes`, `dlBufferDropBytes`, `dlReleaseDropBytes`, `dlReleaseHarqBytes`, summed over the interval. |

UE-based counts and buffered-byte attribution require the UE to be registered on exactly one of the cell's carriers. H-ARQ PDUs are attributed to their own carrier. The added regression covers one carrier with traffic and no drops, so it supplies no direct regression evidence for multi-carrier attribution or loss/release counters under nonzero drops. [MAC statistics regression](tests/module/MacCarrierStatistics.test) · [Statistics checker](tests/module/lib/check_mac_carrier_statistics.py)

## Other fixes and new scenarios

| Change | Effect |
| --- | --- |
| Ethernet QoS and bearer matching | `HeaderPacketFilter` resolves unindexed protocol/class expressions such as `ethernetmac.dest` to the first dissected chunk, preserving explicit indices and packet-name patterns. The QoS rule set and bearer configurator both use it. This repairs an Ethernet header lookup that could select the FCS, with no external INET patch. [Filter](src/simu5g/common/HeaderPacketFilter.h) · [Unit regression](tests/unit/HeaderPacketFilter.test) |
| Sidelink bearer release | `ConnectionControlUeD2D` stores the peer ID locally before using `std::minmax`, preventing dangling references while retaining the ordering of the pair. [Sidelink RRC](src/simu5g/stack/d2d/rrc/ConnectionControlUeD2D.cc) |
| Background-cell indexing | `BackgroundCellChannelModel` maps a carrier-local band to the interfering base station's cell-wide band for DL occupancy. The isolated change affects secondary-carrier background-cell results. Background UEs are outside the study scope. [Implementation](src/simu5g/background/cell/BackgroundCellChannelModel.cc) |
| `SatelliteLink` | Fixed UE and stationary 600 km satellite, 2 GHz, fixed LOS and DL CBR. The 2-second example isolates the service-link budget and flight time. [Example](simulations/ntn/README.md#satellitelink) |
| `LeoPass` | A moving 600 km platform, a ground gNB and a moving UE, with a spherical LEO subpoint speed and terrestrial/satellite handover. The 20-second example exercises the changing geometry and radio path. [Example](simulations/ntn/README.md#leopass) |
| `CarrierGroups` | Two gNBs on 2 and 5 GHz with four single-carrier UEs split into two groups. The 22-second example exercises discovery and handover on each frequency. The configuration provides carrier separation for slicing experiments. [Example](simulations/ntn/README.md#carriergroups) |
| Terrestrial variants | `UMa-38901-Ntn` and `RMa-38901-Ntn` select `NtnChannelModel` with a ground-only gNB. Since `9db4ff5`, they exercise the different per-link state behavior. [Configurations](simulations/channelmodel/omnetpp.ini) |
| Documentation and fixtures | Project README links, a model guide, an implementation audit, the historical October 25 audit snapshot, an examples README and repository guidance were added or extended. The test harness now includes `tests/module/lib` for shared fixtures. [Project README](README.md) · [Guide](doc/ntn-channel-model.md) · [Audit](doc/ntn-tr38811-audit.md) · [Historical audit](doc/ntn-tr38811-audit-baseline-2026-10-25.md) · [Test runner](tests/module/runtest) |

## Configuration and compatibility

| Setting or interface | Current impact |
| --- | --- |
| Existing terrestrial scenarios | `NtnChannelModel` is selected explicitly. Ordinary terrestrial scenarios can still change through shared defaults and scheduler/RRC fixes, particularly moving-UE fading, mixed-numerology interference, handover, per-carrier beacons and busy H-ARQ behavior. [Shared channel settings](src/simu5g/stack/phy/channelmodel/StochasticChannelModel.ned) · [Fingerprint history](tests/fingerprint/README) |
| `motionSource` | Set `positionHistory` consistently on both peers to select the earlier motion calculation. This is a motion compatibility control and does not roll back independent changes in the branch. [Motion implementation](src/simu5g/stack/phy/channelmodel/StochasticChannelModel.cc) |
| `hysteresisFactor` | The default `-1` means unused and legacy `0` aliases `handoverHysteresis=0dB`. Other legacy values fail initialization. The default explicit margin is 1 dB, supported in 0.5 dB steps from 0 to 15 dB. `handoverA3Offset`, `handoverTimeToTrigger` and `handoverFilterCoefficient` default to zero. `handoverMeasurementMaxAge` defaults to 2 s and should exceed beacon spacing plus delay variation. [Controller parameters](src/simu5g/stack/rrc/ConnectionControlUe.ned) |
| Ground and NTN peer configuration | Match propagation, shared state and timing parameters as required by the selected path. Keep the endpoint-specific antenna gains physically appropriate. For ordinary mixed ground/satellite mobility, the UE can support 32 H-ARQ processes while a ground cell uses 16 and a satellite uses 32. [Channel configuration](src/simu5g/stack/phy/channelmodel/NtnChannelModel.ned) · [H-ARQ configuration](src/simu5g/stack/mac/LteMacBase.ned) |
| External C++ extensions | Rebuild custom modules and probes against the branch. `LteFeedbackComputationRealistic` drops its `numBands` constructor argument, `PhyUe::findCandidateEnb` gains an optional coverage output, and the PHY/channel, RRC and MAC classes expose changed virtual interfaces or layouts. The zero-argument `PhyEnb` beacon factory remains usable by subclasses. [CQI class](src/simu5g/stack/phy/feedback/LteFeedbackComputationRealistic.h) · [UE PHY](src/simu5g/stack/phy/PhyUe.h) · [Base-station PHY](src/simu5g/stack/phy/PhyEnb.h) · [Channel model interface](src/simu5g/stack/phy/channelmodel/ChannelModelBase.h) |

## Verification evidence and open issues

### Test additions and recorded results

- **Tests added since `main`**: seven unit cases and 51 module cases. The unit additions cover TR 38.811 formulas, Doppler speed and phase, coverage boundaries, periodic BSR, packet filters and handover policy. The module additions cover NTN state/timing and delivery, terrestrial and NTN interference, mobility, handover, per-carrier beacon/CQI behavior, RAC and DL retransmission eligibility, H-ARQ counts and carrier statistics. The file inventory lists all fixtures and checkers. [Unit test README](tests/unit/README) · [Module test README](tests/module/README)
- **2026-10-31 shared channel and timing snapshot (`968b95e`, debug)**: 20 unit and 43 module tests passed, with the existing `TwoSessionsPerUe` expected failure. All 226 fingerprint runs completed, with 12 matching stored values and 214 differing locally. At this snapshot the earlier motion mode reproduced the pre-motion-change local values, and the default motion mode changed 61 moving-UE rows. [Verification history](tests/fingerprint/README) · [Implementation audit](doc/ntn-tr38811-audit.md)
- **2026-11-01 through 2026-11-02 (`dc25d5b` through `b94716f`, debug)**: per-carrier beacons had 42 identical local fingerprints in 44 selected controls, with two event-only changes. The CQI correction reproduced all 226 configurations against its pre-fix control and a 12/6-band UL run that previously aborted completed. The handover-policy, RAC and coverage changes then received successive full fingerprint controls. At `b94716f`, 22 unit and 55 module tests passed plus the expected `TwoSessionsPerUe` failure. Its 225 completed fingerprint rows were identical to the immediate control, and both aborted `FileTransfer-D2D` at 5.143 s with an H-ARQ busy-process error. [Verification records](AGENTS.md) · [Coverage and handover audit](doc/ntn-tr38811-audit.md)
- **November scheduler, statistics and H-ARQ work**: `8aec425` reports independent controls for DL retransmission masking and grant sizing, and a partial fingerprint comparison that excluded the final DL eligibility guard. `1cf6272` reports a passing debug module suite apart from the existing expected failure, including LTE/NR process sizing, 16 → 32 → 16 handover and rejection of mismatched D2D counts. The small-grant fix in `78fc9d0` reports successful stress-scenario reruns for selected configurations. `1f993e3` reports simulator checks with 20 train UEs moving as a group, including detach/reattach, and an empty-leader control matching 25,379 saved scalars. [Commit history](#commit-by-commit-history) · [Module test coverage](tests/module/README)
- **Current tip (`9db4ff5`, debug, 2026-11-15)**: the commit reports a clean build and 63 passing module tests plus the expected `TwoSessionsPerUe` failure. It records selected ordinary/NTN controls, repeatability with the same seed set, different results with another seed set, rejection of an explicit `spatialConsistency` mismatch and `handoverDelta=0`, and completion of `LeoPass` with `handoverDelta=3ms`. The added per-link/spatial behavior has no dedicated checked-in regression at this tip. A full tip-versus-`main` fingerprint sweep and fresh release/CI results are not recorded. [Current-tip commit](#commit-by-commit-history) · [Current channel configuration](src/simu5g/stack/phy/channelmodel/NtnChannelModel.ned)
- **Measured effect of the tip's ground-link change**: against `1f993e3`, the commit reports that the median `UMa-38901-Ntn` CQI-versus-reception path-loss-plus-shadowing gap of 13.6 dB fell to agreement within 0.2 dB. In a five-seed control, DL first-transmission error rates went from 20.4% to 9.6% in the UMa variant and from 18.0% to 13.3% in the RMa variant. These values describe the tested runs. The separate background-cell indexing change affected secondary-carrier background statistics in the recorded carrier-aggregation and numerology controls, while foreground scalars and cross-node traffic fingerprints agreed. [Current-tip commit](#commit-by-commit-history)
- **Stored fingerprints**: the branch adds four rows to `tests/fingerprint/simulations.csv`: `UMa-38901-Ntn`, `RMa-38901-Ntn`, `SatelliteLink` and `LeoPass`. The existing rows and D2D CSV have no net edits. The new NTN rows were recorded at earlier code snapshots. At the tip, `UMa-38901-Ntn` and `RMa-38901-Ntn` differ from their plain terrestrial counterparts and `LeoPass` differs from its old trajectory. Earlier paired UMa/RMa runs shared a local statistics mismatch against stored values even when the paired models agreed with each other. Compiler contraction and OMNeT++/INET versions matter for these comparisons. Matching a stored hash establishes reproducibility for its ingredients. [Fingerprint CSV](tests/fingerprint/simulations.csv) · [Fingerprint history](tests/fingerprint/README) · [CI configuration](.github/workflows/fingerprint-tests.yml)

### Open issues that affect interpretation

| Issue | Consequence |
| --- | --- |
| Spatial terrestrial peer checks | With the spatial ground path active, the dedicated check compares `spatialConsistency` but bypasses the broader large-scale parameter check. The tip commit records a `correlationDistance` mismatch of 20 m versus 10 m that ran without an error and produced a difference over 3 dB in 92% of receptions. The external-cell LOS lookup also still reads the per-node key that the new ordinary per-link path leaves unset. [Ground link and spatial paths](src/simu5g/stack/phy/channelmodel/NtnChannelModel.cc) · [External cell lookup](src/simu5g/stack/phy/channelmodel/StochasticChannelModel.cc) |
| Handover sensitivity | The tip's recorded two-ground-cell experiment observed repeated handovers under the default 1 dB margin, zero time-to-trigger/filtering and 1-second beacons after states became independent. This is scenario evidence of ping-pong under those conditions. The branch also retains the historically reported `FileTransfer-D2D` busy-process failure exposure with changed handover timing. The pre-policy control reproduced that error when run with `hysteresisFactor=0`. [Handover parameters](src/simu5g/stack/rrc/ConnectionControlUe.ned) · [D2D fingerprint findings](tests/fingerprint/README) |
| Attachment edge cases | The coverage audit records remaining declaration-order/NaN dependence in the initial scan, an RNI collector limitation for attachment from no cell, and incomplete coverage of dual-connectivity cases where the NR leg anchors `Ip2Nic`. [Coverage audit](doc/ntn-tr38811-audit.md#cell-coverage-cutoffs-2026-11-02) |
| Physical and protocol scope | The model uses TR 38.811 large-scale propagation and shared Simu5G fading. A full small-scale channel model, beam patterns, ephemeris, feeder link, and NR-NTN timing advance/scheduling offsets are outside its implemented scope. Deployment-specific Ka gas attenuation must be supplied. CQI is synthesized at the gNB on arrival, and interference is slot-overlap power averaging with current evaluation positions. LEO CBR/TCP and arithmetic regressions leave GEO/RLC timer behavior, receiver tracking and capacity calibration open. [Model scope](doc/ntn-channel-model.md#validation-and-scope) · [Audit limitations](doc/ntn-tr38811-audit.md#4-remaining-problems-and-limits) |
| Documentation drift | Older sections of `AGENTS.md`, the guide, audit and fingerprint notes describe pre-`9db4ff5` behavior for ground LOS and UMa/RMa equivalence. The UMa/RMa configuration comments also still assert equality. The older repository guidance's equal-count H-ARQ rule was superseded for ordinary LTE/NR links by `1cf6272`. [Ground-only configuration comments](simulations/channelmodel/omnetpp.ini) · [Current ground-link code](src/simu5g/stack/phy/channelmodel/NtnChannelModel.cc) · [Current H-ARQ code](src/simu5g/stack/mac/LteMacBase.cc) |

## Commit-by-commit history

| Commit | Date | Contribution |
| --- | --- | --- |
| `f34dc2f` | 2026-10-17 | Introduced `NtnChannelModel`, TR 38.811 large-scale formulas, configurable platform mobility, starter examples and reference tests. |
| `f23b276` | 2026-10-22 | Decoupled `ntnLos` from ground LOS, gated ionospheric scintillation by platform height, corrected Doppler inputs and added endpoint checks and Ka warnings. Its intermediate defaults were superseded later. |
| `3341362` | 2026-10-27 | Matched spherical Doppler to slant-range derivatives, kept the flat compatibility projection, expanded geometry regressions and documented the audit. |
| `c91e66e` | 2026-10-31 | Fixed unindexed Ethernet header matching for QoS and bearer filters. |
| `77d16dc` | 2026-10-31 | Fixed the lifetime of the peer ID used in sidelink bearer release. |
| `968b95e` | 2026-10-31 | Corrected shared NTN link state and endpoint gains, added service-link flight time and timed interference, integrated reported mobility, aligned NR UE slots, and fixed related H-ARQ/BSR/MAC lifecycle behavior. |
| `dc25d5b` | 2026-11-01 | Advertised beacons on every configured carrier and added `CarrierGroups` and handover checks. |
| `0f020dc` | 2026-11-01 | Corrected per-carrier CQI generation and AMC feedback storage for unequal carrier widths. |
| `cbd2d05` | 2026-11-01 | Replaced sign-dependent handover hysteresis with explicit dB hysteresis and coherent per-cell measurements, expiry and revalidation. |
| `35bd971` | 2026-11-01 | Isolated foreground RAC eligibility by UE while preserving common band constraints. |
| `b94716f` | 2026-11-02 | Enforced real coverage cutoffs in link evaluation and initial cell association, including coherent detached startup. |
| `8aec425` | 2026-11-04 | Fixed DL SI/SO grants, retransmission masks/band indices and busy H-ARQ eligibility. Added optional per-carrier RB recording. |
| `93ae80e` | 2026-11-04 | Added UE RRC handover report and execution-start observations. |
| `f20f409` | 2026-11-06 | Implemented DL load/loss counters per carrier and optimized queue-demand and AMC calculations. |
| `b9f5edb` | 2026-11-06 | Added the MAC statistics module regression and checker. It has the same subject as `f20f409` but adds only those test files. |
| `1cf6272` | 2026-11-08 | Allowed ordinary LTE/NR links to use the serving cell's H-ARQ count within the UE's configured capability. |
| `78fc9d0` | 2026-11-09 | Corrected gNB RLC/MAC bookkeeping when very small NR DL grants request zero SDUs or receive an empty RLC response. |
| `1f993e3` | 2026-11-12 | Added opt-in leader/follower handover, attachment and detachment. |
| `9db4ff5` | 2026-11-15 | Added terrestrial per-link state to `NtnChannelModel`, optional spatial state, configurable `handoverDelta`, and a second-carrier background-cell interference index fix. |

## Reproducing the comparison

These commands pin the report's endpoints even if either branch later moves. The inventory comes from `git diff --numstat` for that same range.

```sh
git rev-list --left-right --count d9fd832...9db4ff5
git log --reverse --format='%h %ad %s' --date=short d9fd832..9db4ff5
git diff --stat d9fd832 9db4ff5
git diff --check d9fd832 9db4ff5
git diff d9fd832 9db4ff5
```

## Complete file inventory

`A` means added and `M` means modified. `+` and `−` are insertions and deletions between the pinned commits.


### Project documentation and scenarios (9)

| Path | Status | + | − |
| --- | :---: | ---: | ---: |
| [`AGENTS.md`](AGENTS.md) | A | 407 | 0 |
| [`README.md`](README.md) | M | 10 | 2 |
| [`doc/ntn-channel-model.md`](doc/ntn-channel-model.md) | A | 842 | 0 |
| [`doc/ntn-tr38811-audit-baseline-2026-10-25.md`](doc/ntn-tr38811-audit-baseline-2026-10-25.md) | A | 1189 | 0 |
| [`doc/ntn-tr38811-audit.md`](doc/ntn-tr38811-audit.md) | A | 882 | 0 |
| [`simulations/channelmodel/omnetpp.ini`](simulations/channelmodel/omnetpp.ini) | M | 39 | 0 |
| [`simulations/ntn/README.md`](simulations/ntn/README.md) | A | 189 | 0 |
| [`simulations/ntn/demo.xml`](simulations/ntn/demo.xml) | A | 4 | 0 |
| [`simulations/ntn/omnetpp.ini`](simulations/ntn/omnetpp.ini) | A | 313 | 0 |

### Production source and NED (68)

| Path | Status | + | − |
| --- | :---: | ---: | ---: |
| [`src/simu5g/background/cell/BackgroundCellChannelModel.cc`](src/simu5g/background/cell/BackgroundCellChannelModel.cc) | M | 4 | 2 |
| [`src/simu5g/common/HeaderPacketFilter.h`](src/simu5g/common/HeaderPacketFilter.h) | A | 85 | 0 |
| [`src/simu5g/common/QfiRuleSet.cc`](src/simu5g/common/QfiRuleSet.cc) | M | 4 | 2 |
| [`src/simu5g/common/binder/Binder.cc`](src/simu5g/common/binder/Binder.cc) | M | 127 | 0 |
| [`src/simu5g/common/binder/Binder.h`](src/simu5g/common/binder/Binder.h) | M | 74 | 0 |
| [`src/simu5g/common/binder/Binder.ned`](src/simu5g/common/binder/Binder.ned) | M | 6 | 0 |
| [`src/simu5g/common/cellInfo/CellInfo.cc`](src/simu5g/common/cellInfo/CellInfo.cc) | M | 2 | 2 |
| [`src/simu5g/corenetwork/bearerConfigurator/BearerConfigurator.cc`](src/simu5g/corenetwork/bearerConfigurator/BearerConfigurator.cc) | M | 2 | 1 |
| [`src/simu5g/nodes/eNodeB.ned`](src/simu5g/nodes/eNodeB.ned) | M | 4 | 2 |
| [`src/simu5g/stack/d2d/mac/D2dEnbMacBase.h`](src/simu5g/stack/d2d/mac/D2dEnbMacBase.h) | M | 3 | 0 |
| [`src/simu5g/stack/d2d/mac/D2dUeMacBase.h`](src/simu5g/stack/d2d/mac/D2dUeMacBase.h) | M | 3 | 0 |
| [`src/simu5g/stack/d2d/mac/NrMacUeD2D.ned`](src/simu5g/stack/d2d/mac/NrMacUeD2D.ned) | M | 4 | 0 |
| [`src/simu5g/stack/d2d/mac/amc/D2dAmcHelper.cc`](src/simu5g/stack/d2d/mac/amc/D2dAmcHelper.cc) | M | 11 | 7 |
| [`src/simu5g/stack/d2d/mac/amc/D2dAmcHelper.h`](src/simu5g/stack/d2d/mac/amc/D2dAmcHelper.h) | M | 1 | 1 |
| [`src/simu5g/stack/d2d/mac/harq/LteHarqBufferRxD2D.cc`](src/simu5g/stack/d2d/mac/harq/LteHarqBufferRxD2D.cc) | M | 4 | 0 |
| [`src/simu5g/stack/d2d/rrc/ConnectionControlUeD2D.cc`](src/simu5g/stack/d2d/rrc/ConnectionControlUeD2D.cc) | M | 2 | 1 |
| [`src/simu5g/stack/mac/LteMacBase.cc`](src/simu5g/stack/mac/LteMacBase.cc) | M | 40 | 1 |
| [`src/simu5g/stack/mac/LteMacBase.h`](src/simu5g/stack/mac/LteMacBase.h) | M | 20 | 0 |
| [`src/simu5g/stack/mac/LteMacBase.ned`](src/simu5g/stack/mac/LteMacBase.ned) | M | 4 | 0 |
| [`src/simu5g/stack/mac/LteMacEnb.cc`](src/simu5g/stack/mac/LteMacEnb.cc) | M | 154 | 1 |
| [`src/simu5g/stack/mac/LteMacEnb.h`](src/simu5g/stack/mac/LteMacEnb.h) | M | 37 | 0 |
| [`src/simu5g/stack/mac/LteMacEnb.ned`](src/simu5g/stack/mac/LteMacEnb.ned) | M | 36 | 0 |
| [`src/simu5g/stack/mac/LteMacUe.cc`](src/simu5g/stack/mac/LteMacUe.cc) | M | 124 | 7 |
| [`src/simu5g/stack/mac/LteMacUe.h`](src/simu5g/stack/mac/LteMacUe.h) | M | 38 | 1 |
| [`src/simu5g/stack/mac/LteMacUe.ned`](src/simu5g/stack/mac/LteMacUe.ned) | M | 9 | 0 |
| [`src/simu5g/stack/mac/NrMacUe.cc`](src/simu5g/stack/mac/NrMacUe.cc) | M | 129 | 3 |
| [`src/simu5g/stack/mac/NrMacUe.h`](src/simu5g/stack/mac/NrMacUe.h) | M | 33 | 0 |
| [`src/simu5g/stack/mac/NrMacUe.ned`](src/simu5g/stack/mac/NrMacUe.ned) | M | 17 | 0 |
| [`src/simu5g/stack/mac/amc/LteAmc.cc`](src/simu5g/stack/mac/amc/LteAmc.cc) | M | 10 | 4 |
| [`src/simu5g/stack/mac/amc/LteAmc.h`](src/simu5g/stack/mac/amc/LteAmc.h) | M | 6 | 0 |
| [`src/simu5g/stack/mac/amc/NrAmc.cc`](src/simu5g/stack/mac/amc/NrAmc.cc) | M | 7 | 3 |
| [`src/simu5g/stack/mac/amc/NrAmc.h`](src/simu5g/stack/mac/amc/NrAmc.h) | M | 1 | 1 |
| [`src/simu5g/stack/mac/buffer/harq/LteHarqBufferRx.cc`](src/simu5g/stack/mac/buffer/harq/LteHarqBufferRx.cc) | M | 5 | 0 |
| [`src/simu5g/stack/mac/scheduler/LteSchedulerEnb.cc`](src/simu5g/stack/mac/scheduler/LteSchedulerEnb.cc) | M | 167 | 1 |
| [`src/simu5g/stack/mac/scheduler/LteSchedulerEnb.h`](src/simu5g/stack/mac/scheduler/LteSchedulerEnb.h) | M | 54 | 0 |
| [`src/simu5g/stack/mac/scheduler/LteSchedulerEnbDl.cc`](src/simu5g/stack/mac/scheduler/LteSchedulerEnbDl.cc) | M | 37 | 5 |
| [`src/simu5g/stack/mac/scheduler/LteSchedulerEnbUl.cc`](src/simu5g/stack/mac/scheduler/LteSchedulerEnbUl.cc) | M | 24 | 10 |
| [`src/simu5g/stack/mac/scheduler/LteSchedulerEnbUl.h`](src/simu5g/stack/mac/scheduler/LteSchedulerEnbUl.h) | M | 4 | 0 |
| [`src/simu5g/stack/mac/scheduler/NrSchedulerGnbUl.cc`](src/simu5g/stack/mac/scheduler/NrSchedulerGnbUl.cc) | M | 14 | 11 |
| [`src/simu5g/stack/phy/PhyBase.cc`](src/simu5g/stack/phy/PhyBase.cc) | M | 28 | 1 |
| [`src/simu5g/stack/phy/PhyBase.h`](src/simu5g/stack/phy/PhyBase.h) | M | 5 | 1 |
| [`src/simu5g/stack/phy/PhyEnb.cc`](src/simu5g/stack/phy/PhyEnb.cc) | M | 22 | 7 |
| [`src/simu5g/stack/phy/PhyEnb.h`](src/simu5g/stack/phy/PhyEnb.h) | M | 3 | 0 |
| [`src/simu5g/stack/phy/PhyEnb.ned`](src/simu5g/stack/phy/PhyEnb.ned) | M | 3 | 2 |
| [`src/simu5g/stack/phy/PhyUe.cc`](src/simu5g/stack/phy/PhyUe.cc) | M | 11 | 1 |
| [`src/simu5g/stack/phy/PhyUe.h`](src/simu5g/stack/phy/PhyUe.h) | M | 6 | 1 |
| [`src/simu5g/stack/phy/channelmodel/ChannelModelBase.h`](src/simu5g/stack/phy/channelmodel/ChannelModelBase.h) | M | 20 | 0 |
| [`src/simu5g/stack/phy/channelmodel/DopplerPhase.h`](src/simu5g/stack/phy/channelmodel/DopplerPhase.h) | A | 38 | 0 |
| [`src/simu5g/stack/phy/channelmodel/NodeMotionRegistry.cc`](src/simu5g/stack/phy/channelmodel/NodeMotionRegistry.cc) | A | 135 | 0 |
| [`src/simu5g/stack/phy/channelmodel/NodeMotionRegistry.h`](src/simu5g/stack/phy/channelmodel/NodeMotionRegistry.h) | A | 97 | 0 |
| [`src/simu5g/stack/phy/channelmodel/NtnChannelModel.cc`](src/simu5g/stack/phy/channelmodel/NtnChannelModel.cc) | A | 743 | 0 |
| [`src/simu5g/stack/phy/channelmodel/NtnChannelModel.h`](src/simu5g/stack/phy/channelmodel/NtnChannelModel.h) | A | 394 | 0 |
| [`src/simu5g/stack/phy/channelmodel/NtnChannelModel.ned`](src/simu5g/stack/phy/channelmodel/NtnChannelModel.ned) | A | 288 | 0 |
| [`src/simu5g/stack/phy/channelmodel/StochasticChannelModel.cc`](src/simu5g/stack/phy/channelmodel/StochasticChannelModel.cc) | M | 304 | 47 |
| [`src/simu5g/stack/phy/channelmodel/StochasticChannelModel.h`](src/simu5g/stack/phy/channelmodel/StochasticChannelModel.h) | M | 87 | 2 |
| [`src/simu5g/stack/phy/channelmodel/StochasticChannelModel.ned`](src/simu5g/stack/phy/channelmodel/StochasticChannelModel.ned) | M | 21 | 0 |
| [`src/simu5g/stack/phy/channelmodel/Tr38811PathLossModel.cc`](src/simu5g/stack/phy/channelmodel/Tr38811PathLossModel.cc) | A | 310 | 0 |
| [`src/simu5g/stack/phy/channelmodel/Tr38811PathLossModel.h`](src/simu5g/stack/phy/channelmodel/Tr38811PathLossModel.h) | A | 289 | 0 |
| [`src/simu5g/stack/phy/feedback/LteFeedbackComputationRealistic.cc`](src/simu5g/stack/phy/feedback/LteFeedbackComputationRealistic.cc) | M | 4 | 4 |
| [`src/simu5g/stack/phy/feedback/LteFeedbackComputationRealistic.h`](src/simu5g/stack/phy/feedback/LteFeedbackComputationRealistic.h) | M | 6 | 4 |
| [`src/simu5g/stack/phy/feedback/LteSummaryBuffer.cc`](src/simu5g/stack/phy/feedback/LteSummaryBuffer.cc) | M | 5 | 1 |
| [`src/simu5g/stack/rrc/ConnectionControlEnb.cc`](src/simu5g/stack/rrc/ConnectionControlEnb.cc) | M | 17 | 0 |
| [`src/simu5g/stack/rrc/ConnectionControlEnb.h`](src/simu5g/stack/rrc/ConnectionControlEnb.h) | M | 10 | 0 |
| [`src/simu5g/stack/rrc/ConnectionControlUe.cc`](src/simu5g/stack/rrc/ConnectionControlUe.cc) | M | 180 | 89 |
| [`src/simu5g/stack/rrc/ConnectionControlUe.h`](src/simu5g/stack/rrc/ConnectionControlUe.h) | M | 35 | 23 |
| [`src/simu5g/stack/rrc/ConnectionControlUe.ned`](src/simu5g/stack/rrc/ConnectionControlUe.ned) | M | 54 | 3 |
| [`src/simu5g/stack/rrc/HandoverMeasurements.h`](src/simu5g/stack/rrc/HandoverMeasurements.h) | A | 191 | 0 |
| [`src/simu5g/world/radio/LteChannelControl.cc`](src/simu5g/world/radio/LteChannelControl.cc) | M | 7 | 0 |

### Fingerprint tests (2)

| Path | Status | + | − |
| --- | :---: | ---: | ---: |
| [`tests/fingerprint/README`](tests/fingerprint/README) | M | 255 | 0 |
| [`tests/fingerprint/simulations.csv`](tests/fingerprint/simulations.csv) | M | 4 | 0 |

### Module tests and fixtures (65)

| Path | Status | + | − |
| --- | :---: | ---: | ---: |
| [`tests/module/DlRtxBandMask.test`](tests/module/DlRtxBandMask.test) | A | 289 | 0 |
| [`tests/module/HandoverDecisions.test`](tests/module/HandoverDecisions.test) | A | 134 | 0 |
| [`tests/module/HandoverForcedDetachment.test`](tests/module/HandoverForcedDetachment.test) | A | 77 | 0 |
| [`tests/module/HandoverInvalidMargin.test`](tests/module/HandoverInvalidMargin.test) | A | 14 | 0 |
| [`tests/module/HandoverLegacyFactor.test`](tests/module/HandoverLegacyFactor.test) | A | 14 | 0 |
| [`tests/module/HandoverLegacyZero.test`](tests/module/HandoverLegacyZero.test) | A | 13 | 0 |
| [`tests/module/HandoverNegativeSinr.test`](tests/module/HandoverNegativeSinr.test) | A | 105 | 0 |
| [`tests/module/HarqLinkCount.test`](tests/module/HarqLinkCount.test) | A | 162 | 0 |
| [`tests/module/HarqLinkCountD2d.test`](tests/module/HarqLinkCountD2d.test) | A | 35 | 0 |
| [`tests/module/HarqLinkCountHandover.test`](tests/module/HarqLinkCountHandover.test) | A | 285 | 0 |
| [`tests/module/HarqLinkCountLte.test`](tests/module/HarqLinkCountLte.test) | A | 164 | 0 |
| [`tests/module/HarqProcessMismatch.test`](tests/module/HarqProcessMismatch.test) | A | 33 | 0 |
| [`tests/module/LteNtnUlHarq.test`](tests/module/LteNtnUlHarq.test) | A | 62 | 0 |
| [`tests/module/MacCarrierStatistics.test`](tests/module/MacCarrierStatistics.test) | A | 47 | 0 |
| [`tests/module/MacHandoverLifecycle.test`](tests/module/MacHandoverLifecycle.test) | A | 333 | 0 |
| [`tests/module/MultiCarrierBeacons.test`](tests/module/MultiCarrierBeacons.test) | A | 307 | 0 |
| [`tests/module/NrNtnDlHarq.test`](tests/module/NrNtnDlHarq.test) | A | 61 | 0 |
| [`tests/module/NrSoDlGrantSizing.test`](tests/module/NrSoDlGrantSizing.test) | A | 144 | 0 |
| [`tests/module/NtnAnisotropicPlatformUeFirst.test`](tests/module/NtnAnisotropicPlatformUeFirst.test) | A | 78 | 0 |
| [`tests/module/NtnCoverage.test`](tests/module/NtnCoverage.test) | A | 346 | 0 |
| [`tests/module/NtnCoverageMismatch.test`](tests/module/NtnCoverageMismatch.test) | A | 30 | 0 |
| [`tests/module/NtnInconsistentParameters.test`](tests/module/NtnInconsistentParameters.test) | A | 31 | 0 |
| [`tests/module/NtnInconsistentPropagationDelay.test`](tests/module/NtnInconsistentPropagationDelay.test) | A | 36 | 0 |
| [`tests/module/NtnInterferenceCarrierCrossDelay.test`](tests/module/NtnInterferenceCarrierCrossDelay.test) | A | 22 | 0 |
| [`tests/module/NtnInterferenceCarrierCrossZeroDelay.test`](tests/module/NtnInterferenceCarrierCrossZeroDelay.test) | A | 22 | 0 |
| [`tests/module/NtnInterferenceCarrierSameDelay.test`](tests/module/NtnInterferenceCarrierSameDelay.test) | A | 22 | 0 |
| [`tests/module/NtnInterferenceCarrierSameZeroDelay.test`](tests/module/NtnInterferenceCarrierSameZeroDelay.test) | A | 22 | 0 |
| [`tests/module/NtnInterferenceHistoryExceeded.test`](tests/module/NtnInterferenceHistoryExceeded.test) | A | 36 | 0 |
| [`tests/module/NtnInterferenceHistoryRetention.test`](tests/module/NtnInterferenceHistoryRetention.test) | A | 120 | 0 |
| [`tests/module/NtnInterferenceHistoryUnbounded.test`](tests/module/NtnInterferenceHistoryUnbounded.test) | A | 35 | 0 |
| [`tests/module/NtnInterferenceMixedNumerology.test`](tests/module/NtnInterferenceMixedNumerology.test) | A | 157 | 0 |
| [`tests/module/NtnInterferenceMixedNumerologyZeroDelay.test`](tests/module/NtnInterferenceMixedNumerologyZeroDelay.test) | A | 161 | 0 |
| [`tests/module/NtnInterferenceTiming.test`](tests/module/NtnInterferenceTiming.test) | A | 159 | 0 |
| [`tests/module/NtnLinkWithoutUeId.test`](tests/module/NtnLinkWithoutUeId.test) | A | 197 | 0 |
| [`tests/module/NtnLosConsistency.test`](tests/module/NtnLosConsistency.test) | A | 105 | 0 |
| [`tests/module/NtnRuntime.test`](tests/module/NtnRuntime.test) | A | 276 | 0 |
| [`tests/module/NtnShadowingMobility.test`](tests/module/NtnShadowingMobility.test) | A | 136 | 0 |
| [`tests/module/NtnSlotAlignment.test`](tests/module/NtnSlotAlignment.test) | A | 57 | 0 |
| [`tests/module/NtnSlotAlignmentGuard.test`](tests/module/NtnSlotAlignmentGuard.test) | A | 58 | 0 |
| [`tests/module/NtnTcpDelivery.test`](tests/module/NtnTcpDelivery.test) | A | 47 | 0 |
| [`tests/module/NtnTcpFading.test`](tests/module/NtnTcpFading.test) | A | 55 | 0 |
| [`tests/module/NtnTerrestrialHistory.test`](tests/module/NtnTerrestrialHistory.test) | A | 83 | 0 |
| [`tests/module/README`](tests/module/README) | M | 218 | 2 |
| [`tests/module/RacBandIsolationLte.test`](tests/module/RacBandIsolationLte.test) | A | 53 | 0 |
| [`tests/module/RacBandIsolationNr.test`](tests/module/RacBandIsolationNr.test) | A | 58 | 0 |
| [`tests/module/TerrestrialDoppler.test`](tests/module/TerrestrialDoppler.test) | A | 183 | 0 |
| [`tests/module/TerrestrialInterferenceMu1.test`](tests/module/TerrestrialInterferenceMu1.test) | A | 32 | 0 |
| [`tests/module/TerrestrialInterferenceMu2.test`](tests/module/TerrestrialInterferenceMu2.test) | A | 32 | 0 |
| [`tests/module/TerrestrialInterferenceMu3.test`](tests/module/TerrestrialInterferenceMu3.test) | A | 32 | 0 |
| [`tests/module/TerrestrialInterferenceMu4.test`](tests/module/TerrestrialInterferenceMu4.test) | A | 32 | 0 |
| [`tests/module/UlHarqNoFreeProcess.test`](tests/module/UlHarqNoFreeProcess.test) | A | 35 | 0 |
| [`tests/module/UnequalCarrierWidthCqi.test`](tests/module/UnequalCarrierWidthCqi.test) | A | 287 | 0 |
| [`tests/module/lib/NtnInterferenceCarrierBandsNetwork.ned`](tests/module/lib/NtnInterferenceCarrierBandsNetwork.ned) | A | 40 | 0 |
| [`tests/module/lib/RacBandIsolation.h`](tests/module/lib/RacBandIsolation.h) | A | 159 | 0 |
| [`tests/module/lib/TerrestrialInterferenceNetwork.ned`](tests/module/lib/TerrestrialInterferenceNetwork.ned) | A | 9 | 0 |
| [`tests/module/lib/TerrestrialInterferenceProbes.h`](tests/module/lib/TerrestrialInterferenceProbes.h) | A | 56 | 0 |
| [`tests/module/lib/check_mac_carrier_statistics.py`](tests/module/lib/check_mac_carrier_statistics.py) | A | 21 | 0 |
| [`tests/module/lib/check_ntn_alignment.py`](tests/module/lib/check_ntn_alignment.py) | A | 78 | 0 |
| [`tests/module/lib/check_ntn_carrier_interference.py`](tests/module/lib/check_ntn_carrier_interference.py) | A | 178 | 0 |
| [`tests/module/lib/check_ntn_interference.py`](tests/module/lib/check_ntn_interference.py) | A | 346 | 0 |
| [`tests/module/lib/check_ntn_tcp.py`](tests/module/lib/check_ntn_tcp.py) | A | 15 | 0 |
| [`tests/module/lib/check_terrestrial_interference.py`](tests/module/lib/check_terrestrial_interference.py) | A | 262 | 0 |
| [`tests/module/lib/ntn_carrier_interference.ini`](tests/module/lib/ntn_carrier_interference.ini) | A | 85 | 0 |
| [`tests/module/lib/terrestrial_interference.ini`](tests/module/lib/terrestrial_interference.ini) | A | 91 | 0 |
| [`tests/module/runtest`](tests/module/runtest) | M | 1 | 1 |

### Unit tests and fixtures (10)

| Path | Status | + | − |
| --- | :---: | ---: | ---: |
| [`tests/unit/HandoverMeasurements.test`](tests/unit/HandoverMeasurements.test) | A | 166 | 0 |
| [`tests/unit/HeaderPacketFilter.test`](tests/unit/HeaderPacketFilter.test) | A | 60 | 0 |
| [`tests/unit/NtnCoverage.test`](tests/unit/NtnCoverage.test) | A | 163 | 0 |
| [`tests/unit/NtnDopplerPhase.test`](tests/unit/NtnDopplerPhase.test) | A | 36 | 0 |
| [`tests/unit/NtnDopplerSpeed.test`](tests/unit/NtnDopplerSpeed.test) | A | 194 | 0 |
| [`tests/unit/README`](tests/unit/README) | M | 24 | 1 |
| [`tests/unit/Tr38811PathLoss.test`](tests/unit/Tr38811PathLoss.test) | A | 245 | 0 |
| [`tests/unit/UePeriodicBsr.test`](tests/unit/UePeriodicBsr.test) | A | 112 | 0 |
| [`tests/unit/lib/MacTestStubs.h`](tests/unit/lib/MacTestStubs.h) | M | 6 | 0 |
| [`tests/unit/pathloss_reference.py`](tests/unit/pathloss_reference.py) | M | 273 | 2 |
