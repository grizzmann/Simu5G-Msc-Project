# NTN examples

These examples use `NtnChannelModel`, a TR 38.811-based **large-scale**
satellite propagation model with shared Simu5G fading. Read the
[model guide](../../doc/ntn-channel-model.md) for configuration, geometry,
atmospheric settings and limitations. The
[detailed implementation audit](../../doc/ntn-tr38811-audit.md) records what is
verified and what remains incomplete.

## Running

Build Simu5G and INET in matching modes and source the OMNeT++, INET and
Simu5G environments. With a release library, from this directory:

```sh
simu5g -u Cmdenv -f omnetpp.ini -c SatelliteLink -r 0
simu5g -u Cmdenv -f omnetpp.ini -c LeoPass -r 0
simu5g -u Cmdenv -f omnetpp.ini -c CarrierGroups -r 0
```

The `simu5g` wrapper selects release libraries. For matching debug builds use
the existing debug wrapper instead:

```sh
simu5g_dbg -u Cmdenv -f omnetpp.ini -c SatelliteLink -r 0
simu5g_dbg -u Cmdenv -f omnetpp.ini -c LeoPass -r 0
simu5g_dbg -u Cmdenv -f omnetpp.ini -c CarrierGroups -r 0
```

Both wrappers prepare NED paths from the sourced project environments. See
[installation instructions](../../INSTALL.md).

## SatelliteLink

- A stationary satellite at 600 km altitude and a stationary UE 20 km away
  horizontally.
- A 2-GHz carrier, fixed LOS, no shadowing and no fast fading.
- Default spherical range approximately 600.365 km and elevation 87.91 degrees.
- Deterministic downlink SINR approximately **17.461098 dB**, from the
  configured powers, constant gains, cable loss, FSPL and receiver noise.

This checks the end-to-end link budget. Because both nodes are stationary and
fading is disabled, it does not validate moving-satellite Doppler, blockage,
statistical fading or antenna beams. Service-link flight time and UE-local
slot timing are enabled.

## LeoPass

- A terrestrial gNB at 25 m and a moving satellite at 600 km share a 2-GHz
  carrier with interference enabled; with one UE the cell not serving it
  carries no traffic, so no interference arises (see below).
- The UE moves at 30 m/s; terrestrial and satellite links use their separate
  LOS controls. Satellite terminal environment is `Suburban`.
- The satellite uses `LinearMobility` at **6910.888225 m/s surface speed**.
  With spherical geometry this corresponds to the circular orbital speed
  **7561.733137 m/s at 600 km** on a nonrotating Earth. Its initial x position
  is adjusted to cross x=0 at 10 s.
- Terrestrial coverage is cut off at 1500 m (`terrestrialMaxDistance`, the
  radius of the ground cell, equal in the gNB's and the UEs' channel models). A
  satellite footprint is set with `maxSatelliteSlantDistance` and
  `minElevationAngle`, see doc/ntn-channel-model.md. X2 connectivity and handover are
  configured. The number and timing of handovers depend on the chosen fading
  mode and realization; old handover counts are not acceptance criteria.

This is an illustrative system simulation with dynamic LOS, shadowing and
Jakes fading, not an orbital ephemeris or a complete NTN calibration scenario.
Its default assumes compensation of the common satellite shift. On both the
satellite and the terrestrial link each Jakes path then turns with the UE
displacement integrated from the reported velocity (`motionSource="mobility"`),
and shadowing decorrelates over the reported travelled distance.
`'--**.motionSource="positionHistory"'` reproduces the earlier speed estimate
and fingerprint. To exercise
the paper's radial-speed spread explicitly:

```sh
simu5g_dbg -u Cmdenv -c LeoPass -r 0 '--**.satelliteDoppler=true'
```

Geometry compatibility alone does not reproduce old fading/zero-delay runs.

## CarrierGroups

This configuration demonstrates frequency-separated UE groups on a terrestrial
gNB and a 600-km satellite gNB. Both cells configure 5 GHz as their primary CC
and 2 GHz as their secondary CC, and broadcast a beacon on each carrier.

| UE group | NR carrier configuration | Handover measurement |
|---|---|---|
| `ue[0]`, `ue[1]` | One carrier, mapped to the 2-GHz descriptor | The 2-GHz beacon from each cell |
| `ue[2]`, `ue[3]` | One carrier, mapped to the 5-GHz descriptor | The 5-GHz beacon from each cell |

Each UE's local `nrChannelModel[0]` is its primary carrier even when it maps to
the gNB's secondary CC. The PHY retains its own-primary-carrier and
same-technology beacon filters. No unsupported-carrier beacon becomes a
handover measurement.

All four UEs start attached to the ground cell and move away at 30 m/s, from
1000 to 1660 m over 22 s. With fixed LOS and fading/shadowing off, the ground
link initially wins and then weakens below the satellite within overlapping
coverage. The ground transmit power is 15 dBm; constant satellite gains are
38 dBi at 5 GHz and 30 dBi at 2 GHz. These illustrative budgets place the
crossovers within the short path, with explicit `handoverHysteresis=0dB`,
default zero TTT/unfiltered beacon SINR, and no terrestrial distance cutoff. They are not calibrated antenna/coverage models.
The satellite is stationary to isolate this carrier-group demonstration.
Each UE receives its own 100-B downlink CBR stream every 20 ms.
Service-link flight time, 32 matching H-ARQ processes and NR slot alignment
remain enabled.

In the verified debug run (`-r 0`), the 2-GHz UEs moved directly from ground
cell 1 to satellite cell 2 at about 5.050 s; the 5-GHz UEs did so at about
3.050 s. Every UE received application data before and after its handover,
without an intermediate detached serving-cell state.

Inspect each UE's NR `servingCell` vector and CBR receive statistics when
adapting the example. The feature supports frequency separation for RAN
slicing experiments; it does not add slice admission control, dedicated
schedulers, latency guarantees or lossless handover. The 5-GHz satellite link
uses the model's documented automatic S-band table choice below 6 GHz; this
example does not establish a calibrated 5-GHz NTN channel.

## Important settings

The 2026-10-31 correctness fixes make shadowing follow the UE's reported path
and clear old MAC scheduling/access state at handover. They intentionally change
the `LeoPass` fingerprint; its replacement was recorded after the independent
shadowing and lifecycle regressions passed. The deterministic `SatelliteLink`
fingerprint is unchanged. The channel guide and audit describe the additional
carrier-interference and history-retention regressions.

The supplied finite mobility regions allow automatic finite history retention
(`*.binder.interferenceHistoryMaxDelay = -1s`, the default). A new study with
unbounded regions and a possible delayed platform must set a finite maximum
flight time explicitly. Every actual delay is checked against this reservation;
unbounded history is not a fallback. Reserve the maximum from startup when
creating delayed platforms dynamically. A terrestrial-only stationary base
station does not retain flight history merely because it uses the NTN model.

Both ends of a satellite link must use `NtnChannelModel` on the same carrier.
Satellite PHY transmit direction must be `OMNI`; satellite/UE gains are
constant configured values. Set platform gain on the platform model and UE
gain on the UE model. Other propagation/state settings must agree between the
peers; inconsistent supported parameters are rejected.

The extended `channelControl` range allows satellite beacons and ongoing
handover measurements to reach the UE. Initial association uses a direct
Binder candidate scan, which is a separate path.

The supplied 2-GHz cases normally neglect gaseous attenuation. For Ka satellite
operation around 20 GHz downlink/30 GHz uplink, TR 38.811 requires atmospheric
absorption: supply a frequency-appropriate `zenithAtmosphericAttenuation`.
Zero is the current default; the model warns but does not calculate P.676.

The examples enable periodic buffer status reports on the UE's NR leg
(`periodicBsrTimer = 10ms`, sf10). The MAC default (infinity) reports the
uplink buffer only after a won RAC, which on a satellite link leaves data
that arrives during a transmission waiting for a further RAC round trip; see
the [guide](../../doc/ntn-channel-model.md). The supplied examples carry
downlink traffic only and are not affected.

Data, feedback and broadcasts now include service-link slant-range/c flight
time by default. For a controlled zero-flight-time comparison:

```sh
simu5g_dbg -u Cmdenv -c SatelliteLink -r 0 '--**.ntnPropagationDelay=false'
```

The stationary run-0 received SINR remains 17.461098 dB. The UE's NR MAC
aligns its slot timing to the received downlink (`slotAlignment`, default
on): the mean DL application delay is **7.012601 ms** with flight time, i.e.
the 5 ms of the zero-delay control plus the flight time d = 2.002601 ms plus
the 10 us alignment guard. With `'--**.slotAlignment=false'` each reception
waits for the gNB's own slot boundary and the delay rounds up to 8 ms.

The examples set 32 H-ARQ processes on every base-station MAC and on the
UE's NR leg (the counts must be equal at both ends). With the NR default of 5
the flight round trip stalls H-ARQ: a saturated SatelliteLink downlink then
carries 44% of its zero-delay throughput; the UE warns and records
`harqProcessesAdvised` (10 here). See the
[guide](../../doc/ntn-channel-model.md) for the sizing rule and the guard.

With flight time, multi-cell interference is taken from the interferers'
emissions that arrive during each reception (overlap-weighted slot occupancy,
no symbol-level model). `SatelliteLink` and `LeoPass` have a single UE, so
neither cell sees interference from allocations of the other. `CarrierGroups`
has two UEs on each carrier and uses the ordinary multi-cell interference path.
Flight time uses endpoint positions at
emission. Feeder links, timestamped UE-side CQI measurements and full NTN timer
adaptations are not implemented. Background UEs are excluded. See the audit
before interpreting latency, TCP, beam-edge or full-standard compliance results.
