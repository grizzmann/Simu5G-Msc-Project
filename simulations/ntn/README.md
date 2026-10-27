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
```

The `simu5g` wrapper selects release libraries. For matching debug builds use
the existing debug wrapper instead:

```sh
simu5g_dbg -u Cmdenv -f omnetpp.ini -c SatelliteLink -r 0
simu5g_dbg -u Cmdenv -f omnetpp.ini -c LeoPass -r 0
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
statistical fading, antenna beams or propagation delay.

## LeoPass

- A terrestrial gNB at 25 m and a moving satellite at 600 km share a 2-GHz
  carrier and can interfere with each other.
- The UE moves at 30 m/s; terrestrial and satellite links use their separate
  LOS controls. Satellite terminal environment is `Suburban`.
- The satellite uses `LinearMobility` at 7500 m/s in playground coordinates.
  With spherical geometry that is subpoint surface speed: the mapped physical
  tangential speed is about 8.21 km/s. To represent an orbital speed of
  7.5 km/s at 600 km, the surface speed would be about 6.85 km/s.
- Terrestrial coverage is cut off at 1500 m. X2 connectivity and handover are
  configured. The current run-0 example comments describe three handovers,
  with the final one at approximately 13.05 s.

This is an illustrative system simulation with dynamic LOS, shadowing and
Jakes fading, not an orbital ephemeris or a complete NTN calibration scenario.
Its fingerprint changes when the intended fading behavior changes. Preserve
the current compatibility-mode semantics described in the guide when
comparing with older customized Simu5G results.

## Important settings

Both ends of a satellite link must use `NtnChannelModel` on the same carrier.
Satellite PHY transmit direction must be `OMNI`; satellite/UE gains are
constant configured values. Keep peer propagation and gain parameters
consistent.

The extended `channelControl` range allows satellite beacons and ongoing
handover measurements to reach the UE. Initial association uses a direct
Binder candidate scan, which is a separate path.

The supplied 2-GHz cases normally neglect gaseous attenuation. For Ka satellite
operation around 20 GHz downlink/30 GHz uplink, TR 38.811 requires atmospheric
absorption: supply a frequency-appropriate `zenithAtmosphericAttenuation`.
Zero is the current default; the model warns but does not calculate P.676.

Radio propagation delay is currently zero on the active unicast and broadcast
paths. Background UEs are not part of the current study. See the audit before
interpreting latency, TCP, beam-edge or full-standard compliance results.
