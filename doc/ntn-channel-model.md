# NTN channel model guide

`NtnChannelModel` supports networks containing both terrestrial base stations
and satellite platforms. It implements the large-scale terms of **3GPP
TR 38.811 v15.4.0 (2020-09), section 6.6**, together with a satellite radial-speed
extension to the existing Simu5G Jakes fading. It is not the complete 38.811
fast-fading, antenna or link-level model. Service-link radio flight time is
included by default on the actual unicast and broadcast paths.

The [detailed audit](ntn-tr38811-audit.md) distinguishes verified calculations,
deliberate assumptions, remaining defects and possible extensions. The
[examples](../simulations/ntn/README.md) explain the two supplied simulations.

## Selecting the model

Configure `NtnChannelModel` at both ends of each satellite link, on the same
carrier. For the supplied NR standalone examples:

```ini
*.gnb*.cellularNic.channelModelType = "NtnChannelModel"
*.ue[*].cellularNic.nrChannelModelType = "NtnChannelModel"
```

The correct parameter depends on the NIC/leg: a single-leg NIC uses
`channelModelType`; the NR leg of the dual-stack UE NIC uses
`nrChannelModelType`. Copy the complete component-carrier assignments from a
matching example rather than changing only the type name.

A link is classified as NTN when its base station's `z` coordinate is
**strictly greater** than `satelliteAltitudeThreshold` (default 100 km).
There is no satellite node-type or orbit test. Ordinary `gNodeB` modules are
placed and moved with their mobility modules. The default base-station mobility
remains stationary; `LinearMobility` can approximate a short LEO pass.

Base-station mobility is a parametric submodule: `eNodeB`, and so `gNodeB`,
declares `mobility: <default("StationaryMobility")> like IMobility` so that a
satellite can be given a moving model. A mobility type assignment whose pattern
also matches base stations therefore applies to them too: for example
`**.mobility.typename = "LinearMobility"` with `**.mobility.speed = 10mps`
moves every gNodeB, terrestrial cells included (in `SatelliteLink` the gNodeB
moved 10 m in 1 s), whereas on `main` the fixed `StationaryMobility` submodule
ignored such a line. When reusing an external configuration, scope mobility
keys to the nodes that should move (e.g. `*.ue[*].mobility.typename`,
`*.gnb2.mobility.typename`), or pin the base stations with
`*.gnb*.mobility.typename = "StationaryMobility"` placed before the broad line.

The platform PHY must use `txDirection = "OMNI"`. This avoids applying the
terrestrial sector pattern to a satellite. Here OMNI means that the model uses
a constant configured satellite gain, not that a real satellite has an
isotropic antenna. The implementation rejects a satellite with the terrestrial
anisotropic pattern, also during the initial cell scan of UEs declared before
the platform (the check reads the PHY's `txDirection` parameter), and rejects
ordinary peers that lack `NtnChannelModel` on the carrier. Propagation/state, fading, noise and cable parameters must match
between the endpoints and are checked on first link evaluation. Antenna gains
belong to the physical endpoints and can differ between nodes.

## Large-scale attenuation and gains

For a visible satellite link, the propagation terms are

```text
PL = FSPL + CL + SF + PL_g + PL_s
FSPL = 32.45 + 20 log10(fc_GHz) + 20 log10(d_m)
```

- `d` is the slant range in the selected geometry.
- `CL` is zero in LOS; otherwise it comes from tables 6.6.2-1 to 6.6.2-3.
- `SF` is a Gaussian random variable in dB, with the table's LOS/NLOS sigma.
- `PL_g` is gas absorption, when a nonzero zenith attenuation is supplied.
- `PL_s` is the selected system-level scintillation baseline.

The owning channel model adds shadow fading separately from the stateless
`Tr38811PathLossModel` deterministic sum. Gains are also separate from physical
propagation loss: `getAttenuation()` now returns propagation plus shadowing,
with no gain correction. The received-power and ordinary interference budgets
obtain `antennaGainSatellite` from the actual platform model and
`antennaGainUeSatellite` from the actual UE model on that carrier. Set each gain
on its physical endpoint; copies of that gain on another endpoint are ignored.
For example, changing only the platform gain from 30 to 40 dBi now raises both
its predicted DL CQI power and actual received power by 10 dB.

### Satellite antenna pattern

By default the platform gain is constant in every direction. Setting the
platform's `satelliteBeamwidth` (the full width of the main beam between its
two -3 dB points) gives the platform antenna the normalized pattern of
TR 38.811 v15.4.0 section 6.4.1, a reflector with a circular aperture:

```text
G(theta) = 4 |J1(ka sin(theta)) / (ka sin(theta))|^2    (1 at theta = 0)
ka = 1.6163 / sin(satelliteBeamwidth / 2)
```

`antennaGainSatellite` is then the bore-sight gain. The beam points at the
platform's nadir and moves with it (an Earth-moving beam), and theta is the
angle at the platform between its nadir and the UE
(`Tr38811PathLossModel::nadirAngle()`: the law of sines on the sphere with
`ntnGeometry="spherical"`, 90 deg minus the flat elevation otherwise). ka does
not depend on the carrier, as the report notes, so one beamwidth serves every
carrier of the platform. The pattern is added to the platform gain in
`configureAntennaGains()`, in both directions, which every received-power,
beacon, CQI and interference budget of a link to the platform goes through.
For a platform at 600 km, `satelliteBeamwidth = 4.4127deg` (the 3 dB
beamwidth TR 38.821 table 6.1.1.1-1 gives with a 30 dBi maximum gain for a
50 km LEO beam in the S band) is -3 dB 23.1 km from the sub-platform point,
-21.7 dB at 50 km and -40 dB at 100 km, with nulls between its sidelobes. The
pattern does not change coverage: without a slant range limit, every platform
above `minElevationAngle` stays selectable and interferes through the
pattern. One beam per platform is modelled; multi-beam layouts, beam steering
and frequency reuse between beams are not. `NtnSatelliteBeam` checks the
formula, the beamwidth conversion and the nadir angle against independent
references.

## Geometry and the meaning of mobility speed

| `ntnGeometry` | Elevation and path-loss range | Satellite Doppler speed |
|---|---|---|
| `spherical` (default) | Horizontal separation is a great-circle surface arc; height difference is platform height above the terminal; range follows equation 6.6-3. | Magnitude of the derivative of that spherical range. |
| `flat` | Literal Cartesian elevation and Euclidean distance. | Paper equation 13 on the Cartesian positions and velocities. |
| `flatElevationSphericalRange` | Flat elevation followed by equation 6.6-3. A deliberately mixed compatibility geometry. | Paper equation 13 on the flat playground vectors, preserving legacy behavior. |

The last option is not a consistent Earth geometry. It exists to reproduce
the assumptions of Simu5G 1.3.0's customized `NRChannelModel_Hybrid`.
`Tr38811PathLossModel::slantRangeRate()` can differentiate all three range
functions, but current satellite Doppler uses that derivative **only for the
spherical mode**. It deliberately uses the flat projection in both flat modes.
For `flat`, that projection is also the magnitude of the Euclidean range
derivative; only the mixed compatibility mode has the documented mismatch.

For spherical geometry, with surface separation `s`, height difference `h`,
and `R = 6371 km`:

```text
gamma = s / R
horizontal component = (R + h) sin(gamma)
vertical component = h cos(gamma) - 2 R sin²(gamma/2)
elevation = atan2(vertical component, horizontal component)
d = sqrt(R² sin²(elevation) + h² + 2 h R) - R sin(elevation)
```

The terminal is treated as lying on the reference sphere and `h` is the
endpoint height difference. This is a distance-based playground mapping, not
a global ECEF coordinate/orbit implementation.

For a constant-altitude great-circle pass over a fixed UE, horizontal mobility
speed in spherical mode is the speed of the satellite's **subpoint along
Earth's surface**. Convert a desired physical orbital speed using

```text
v_surface = v_orbit * R / (R + h)
```

For a circular orbit at 600 km, `sqrt(mu/(R+h))`, with
`mu=3.986004418e14 m^3/s^2`, gives 7561.733137 m/s. The example therefore uses
**6910.888225 m/s surface speed**, with its starting position adjusted to cross
`x=0` at 10 s. A physical speed of 7.5 km/s would instead require about
6.85 km/s surface speed. This convention assumes a nonrotating Earth. Linear
motion is an illustrative pass, not an ephemeris or orbital-dynamics model. General
2D playground motion is only a local distance mapping: arbitrary changing
azimuth does not preserve a global surface-speed norm.

## LOS, shadowing and fast fading

`ntnLos` independently controls satellite LOS:

- `dynamic`: draw from table 6.6.1-1 on first use and after the configured UE
  movement or satellite elevation change.
- `los` (default): fixed LOS; useful for a deterministic link budget and the satellite
  LOS operation assumed in section 7.1.
- `nlos`: fixed NLOS; useful for controlled sensitivity studies.

Terrestrial `dynamicLos` and `fixedLos` do not select satellite LOS.
Table values are taken at the nearest 10-degree reference angle by default.
An exact midpoint selects the higher angle. Optional interpolation is a
compatibility extension. The tropospheric table reuses this same lookup rule;
the report does not separately prescribe its between-row interpolation rule.

NTN state is keyed by `(UE, platform)`. Shadowing uses a standardized normal
deviate multiplied by the current sigma, avoiding an incorrectly scaled
marginal distribution as sigma changes. Its exponential update uses the UE's
cumulative path through mobility reports since that link's previous draw.
Stops do not accrue distance, starting does not apply the new speed to a prior
stationary interval, and travel between channel evaluations is retained,
including an out-and-back path. Curved motion is approximated by the polyline
through reports; adequate mobility sampling remains necessary. The moving-platform LOS redraw rule and this
temporal shadowing process are implementation choices; section 6.5.1 describes
drop-based simulations and does not validate these time-series rules.

The UE owns the LOS state, its movement/elevation redraw anchors and the
shadowing deviate/RNG for each platform on the carrier. CQI, reception and
ordinary interference use the same large-scale realization, including redraws.
DL CQI and reception also share the UE's Jakes paths and evaluate them with
the same Doppler phase (see below).
Initial candidate scans use the actual evaluating UE identity before its UE-list
registration, rather than creating a separate anonymous NTN channel. A link
built without a UE identity (a legacy coordinate-only caller) and a background
UE's link keep their state in the evaluating model instead of failing. The
velocities used for Doppler and path lengths used for shadowing come from one
mobility listener per simulation, shared by all channel models. Anonymous links
have no identified UE mobility history and retain their existing fixed deviate.

Fast fading remains Simu5G's Jakes/Rayleigh implementation: `numFadingPaths`
equal-power rays with exponential delays, without a LOS ray. It does not
provide the report's ITU two-state/Loo/Rician model, NTN geometry-based
stochastic cluster parameters or NTN-CDL/TDL profiles.

### Doppler

TR 38.811 v15.4.0 section 6.7.1 (and section 6.9.2 for the TDL models) takes a
Jakes spectrum for the UE motion and adds the Doppler shift of the satellite
motion, `f_d,sat = (v_sat / c) (R / (R + h)) cos(alpha) f_c`, to all paths.
Section 6.8.1 gives the general phase, `2 pi / lambda` times the integral of
`r_rx . v_rx + r_tx . v_tx`. A shift common to all paths multiplies the channel
by a unit phasor and leaves the per-band power `|H|^2`, which is all Simu5G
evaluates, unchanged. Sections 7.1 and 7.3.2.3.3 note that the shift can be
pre/post-compensated from the satellite ephemeris.

- `satelliteDoppler=false` (default) assumes that compensation. With the
  default `motionSource="mobility"`, Jakes path `i` turns by
  `(fc / c) (cos a_i, sin a_i) . D(t)`. Here `a_i` is its uniform horizontal
  arrival azimuth and `D(t)` the UE displacement integrated from the
  velocities its mobility model reports. This is section 6.8.1's receive-side
  term for fixed arrival directions, and each path has the Doppler frequency
  `(fc / c) v cos(a_i - heading)`, i.e. the Jakes spectrum of the reported UE
  speed. The satellite-side term is the same for all paths, because the
  departure spreads are zero (NOTE 8 of the section 6.7.2 tables), and is the
  compensated shift. Terrestrial links use the same rule, with the base station fixed.
- `satelliteDoppler=true` selects the paper's extension (Pradhan and Dawadi,
  section 3.2.5, equations 13-14). The relative radial speed of satellite and
  UE becomes the maximum Doppler frequency of every path, weighted by
  `cos a_i`. Its integral is accumulated over the evaluation times with the
  trapezoidal rule, one history for DL CQI and reception. For a static UE in
  the orbital plane with spherical geometry this speed equals the TR's
  `v_sat (R / (R + h)) cos(alpha)` (unit test NtnDopplerSpeed).

Neither setting simulates receiver tracking, residual carrier offset or ICI.
The default is not a complete TR 38.811 channel implementation.

The default phase depends only on the UE's reported motion, so DL CQI and
reception see the same fading at the same time, whichever model evaluates it.
`D(t)` is exact for velocities that change only at mobility reports
(LinearMobility, the segments of RandomWaypointMobility, stops). A velocity
that also changes between reports (a bounce off the constraint area, a circle)
is held constant until the next report. Arrival directions are fixed, so a UE
that returns to a position returns to the same fading. The radial speed of
`satelliteDoppler=true` is sampled at the evaluations, so that mode still
needs adequate evaluation sampling. Vertical UE motion does not contribute,
as all arrival directions are horizontal.

With `motionSource="mobility"`, terrestrial shadowing also decorrelates over
the distance between the reported positions since its last draw, as NTN
shadowing does. Its exponential update and `correlationDistance` are those of
Simu5G. The terrestrial LOS state remains instance-local, as before.

`motionSource="positionHistory"` reproduces the earlier results exactly (all
226 fingerprint runs). Terrestrial links then use Simu5G's speed estimate: the
distance between the last two positions the model evaluated the link at,
divided by the time between them. It drives the absolute-time Jakes phase
`2 pi (cos a_i f_D t - tau_i fc)` and the terrestrial shadowing distance
(speed times the age of the draw). NTN links integrate the reported UE speed
with the trapezoidal rule. Positions change only at mobility updates
(`updateInterval`, 0.1 s by default), while the channel is evaluated every TTI.
That speed is therefore zero for most evaluations of a moving UE and a spike
after each update: 1 m over 1-2 ms at 10 m/s in the module test
TerrestrialDoppler. The fading is frozen between updates and re-randomized
after them. Main has the same behavior.

## Atmospheric and scintillation settings

`zenithAtmosphericAttenuation` supplies `A_zenith(fc)` in dB:

```text
PL_g = A_zenith(fc) / sin(elevation)
```

Its default is zero. The model warns for Ka-band table selection but does not
automatically compute ITU-R P.676. TR 38.811 table 6.10.1-1 requires gas
absorption for the around-20/30-GHz satellite deployments. Supply an appropriate
frequency-dependent value for the selected atmosphere and carrier. Values
around 0.26 dB at 20 GHz and 0.24 dB at 30 GHz in comments are illustrative
reference-atmosphere estimates, not a universal constant or a value tabulated
by TR 38.811 itself.

Section 6.6.4 normally permits neglecting gas loss below 10 GHz; below
10-degree elevation it recommends calculation above 1 GHz. The supplied
2-GHz examples use a minimum elevation of 10 degrees. Clear-sky operation
omits rain/cloud loss; it does not remove Ka-band gas absorption.

With `scintillationLoss = true`:

- Below 6 GHz, ionospheric loss applies only when
  `equatorialIonosphericScintillation = true` and the platform is at least
  100 km above the terminal. The baseline is 2.2 dB at 2 GHz and scales with
  frequency to the power -1.5. The latitude flag represents the report's
  approximately +/-20-degree equatorial region; it is not inferred from
  mobility coordinates.
- Above 6 GHz, the model uses the report's 99% tropospheric table: 1.08 dB at
  10 degrees, falling to 0.12 dB at 70-90 degrees. Using this 20-GHz Toulouse
  reference table as the above-6-GHz baseline is specified by the report.
- At exactly 6 GHz neither scintillation branch applies, reflecting the
  literal below/above distinction; it is not a calibrated transition band.

## Parameters and defaults

| Parameter | Default | Meaning |
|---|---|---|
| `pathLossType` | `Tr38901` | Terrestrial propagation study, not the satellite model selector. |
| `satelliteAltitudeThreshold` | 100 km | Absolute base-station `z` threshold; strict greater-than test. |
| `ntnScenario` | `Urban` | `DenseUrban`, `Urban`, `Suburban` or `Rural`; last two share tables. |
| `ntnFrequencyBand` | `auto` | `S` or `Ka` table columns; auto selects S below 6 GHz, Ka otherwise. This switch is not a physical definition of Ka-band. |
| `ntnLos` | `los` | Satellite LOS selection, separate from terrestrial LOS settings. |
| `ntnGeometry` | `spherical` | Coordinate-to-Earth mapping described above. |
| `interpolateElevationTables` | false | Optional linear interpolation instead of nearest reference angle. |
| `scintillationLoss` | true | Enable the selected deterministic scintillation baseline. |
| `equatorialIonosphericScintillation` | false | Enable equatorial ionospheric baseline below 6 GHz. |
| `zenithAtmosphericAttenuation` | 0 dB | External gas-loss input; zero disables the term. |
| `losElevationDecorrelation` | 10 degrees | Elevation change since the last LOS draw that triggers a redraw. |
| `antennaGainSatellite` | 25 dBi | Gain read from the physical platform: constant, or the bore-sight gain with `satelliteBeamwidth`. |
| `satelliteBeamwidth` | -1 degree | 3 dB beamwidth of the platform's section-6.4.1 antenna pattern, nadir-pointing; negative keeps the constant gain. Read from the physical platform. |
| `antennaGainUeSatellite` | 5 dBi | Constant gain read from the physical UE. |
| `minElevationAngle` | 10 degrees | Links to a platform seen below this elevation are out of coverage (999 dB); see [Coverage of the cells](#coverage-of-the-cells). |
| `maxSatelliteSlantDistance` | -1 m | Optional platform slant-range cutoff; negative disables it. Must agree between UE and platform. |
| `satelliteDoppler` | false | Opt in to the paper's radial-speed Jakes spread; default assumes compensated satellite shift. |
| `motionSource` | `mobility` | UE motion behind Jakes phase and shadowing decorrelation (shared with terrestrial models); `positionHistory` reproduces earlier results. Must agree between UE and base station. |
| `ntnPropagationDelay` | true | Add selected NTN slant-range/c flight time to unicast, feedback and broadcasts. |
| `terrestrialMaxDistance` | -1 m | Optional terrestrial 3D cutoff, the coverage radius of a ground cell; negative disables it. Must agree between UE and gNB (checked). |

Infrastructure and MAC settings that matter on delayed links (see below):

| Parameter | Default | Meaning |
|---|---|---|
| `Binder.interferenceHistoryMaxDelay` | -1 s | Automatic finite future-delay bound; an explicit finite nonnegative reservation is required when automatic bounds are unavailable. |
| `NrMacUe.slotAlignment` | true | UE slot ticks follow the received downlink: serving-cell flight time plus guard. No effect at zero flight time. |
| `NrMacUe.slotAlignmentGuard` | 10 us | Margin after the received frame end; must exceed the flight-time change between position updates. |
| `harqProcesses` | 5 (NR) | Base station: the count of its cell's links. UE: the most it supports, at least that of every serving cell. About 6 + floor(2d / slot) for a saturated link. |

Inherited settings include `shadowing=true`, `correlationDistance=50m`,
`fading=true`, `fadingType="JAKES"`, `numFadingPaths=6`, `delayRms=363ns`,
noise figures, cable loss and interference controls. Consult the NED declaration
for the exact inherited parameter spellings. None of those generic defaults
constitutes NTN delay-spread or fading calibration.

## Coverage of the cells

Neither kind of cell has a radius parameter of its own. A cell's coverage is
what these optional hard cutoffs leave, on top of the link budget; a link
beyond a cutoff has no signal at all (attenuation `ATT_OUT_OF_COVERAGE`,
999 dB) in every direction and for every frame, beacons included:

| Cell | Cutoff | Default | Footprint |
|---|---|---|---|
| Ground gNodeB (`z` at or below `satelliteAltitudeThreshold`) | `terrestrialMaxDistance` | off | 3D distance to the gNodeB, a disc of about that radius |
| Satellite gNodeB | `minElevationAngle` | 10 degrees | terminal positions from which the platform is seen at or above it |
| Satellite gNodeB | `maxSatelliteSlantDistance` | off | terminal positions within that slant range |

The footprint of a platform is the intersection of its two cutoffs, so the
tighter one defines its radius. For a platform at 600 km with a slant range
limit of 600.52 km, the radius on the ground is 23.9 km with
`ntnGeometry="spherical"` (arc length to the sub-platform point), 26.1 km with
`flatElevationSphericalRange` and 25.0 km with `flat`; the 10 degree minimum
elevation alone would allow 1761 km (spherical), so the slant range limit is
what makes the footprint a spot beam. These figures are closed forms checked by
the `NtnCoverage` unit test. The 1.3.0 hybrid model had the same two limits
enabled by default (5 km, 600.52 km); here they are off, to keep existing
results, and the comment there ("approximately 9.5° minimum elevation angle") did
not match the number: 600.52 km at 600 km altitude is an elevation of 87.5 degrees
(a 9.5-degree elevation would be a slant range of about 1967 km).

A cell's coverage is a property of the cell, shared by both ends of a link:

- `maxSatelliteSlantDistance` and `minElevationAngle` must be equal in the UE's
  and the platform's channel model, and `terrestrialMaxDistance` in the UE's and the
  gNodeB's. The first time a UE's model evaluates a link it checks this and
  stops the run with `inconsistent 'terrestrialMaxDistance'` (or the NTN
  parameter's name) otherwise, because with different values the uplink would
  reach farther or less far than the downlink. A gNodeB whose channel model is not an
  `NtnChannelModel` has no limit to compare with, and the limit then applies
  to the UE's downlink only: use `NtnChannelModel` on both ends.
- The initial cell scan of a UE with `dynamicCellAssociation=true` skips the
  cells it is out of the coverage of. If it is out of the coverage of all the
  cells of its technology and carrier, it starts unattached, as if configured
  with no serving node, instead of joining a cell it cannot hear (before, it
  joined one of them at a received power near -937 dBm, and the first beacon
  measurement detached it again within about one beacon interval); if no cell
  supports its carrier at all, it keeps the configured serving cell as before.
  Beacons are ignored with `enableHandover=false`, so such a UE then stays
  unattached for the whole run. The UE is then in the same state as one
  configured without a serving node: the stack's attachment ledger (which drops
  its uplink packets) and its feedback generator (which sends nothing) are told,
  as the start of a detachment does. A run with 10 moving UEs, X2, handover and
  traffic in both directions is bit-identical in all four fingerprint
  ingredients whether the UEs that start out of coverage are detached by the scan or configured
  without a serving node.
- A UE attaches later, or reattaches, through the beacon of a cell it is in
  the coverage of (`enableHandover=true`: the beacon of an out-of-coverage cell is below
  `minRssi` and never eligible). A UE that leaves the coverage of its cell
  detaches through the same measurement path once its serving signal is below
  `minRssi`. The delay is the beacon interval plus the configured handover
  attachment or detachment time (about 40 ms in the regression test).
- Without `dynamicCellAssociation` the configured serving cell is kept
  whatever the coverage.

The `NtnCoverage` module test covers a ground gNodeB and a satellite gNodeB
with a UE entering and a UE leaving each footprint, with data in both directions
and the feedback of the UE, comparing the instants of attachment and detachment
with the closed-form crossing times, and `NtnCoverageMismatch` the equality check. This establishes the cutoff, scan,
attachment and detachment behavior, not calibrated coverage or capacity: a cutoff
is a step, not an antenna pattern or beam, and inside it the link budget decides.

Limits that are not new but become reachable with a cutoff:

- A UE with a stats collector (`hasRniSupport`, the RNIS/MEC examples) cannot
  attach from nowhere or detach: `Binder::moveUeCollector()` does not accept
  `NODEID_NONE`. This stops the run (an assertion), with or without this change
  and for a UE that leaves coverage as well as for one configured unattached.
- A dual-connectivity UE whose NR leg starts out of coverage is detached like
  any other leg (checked on the DualConnectivity example, equal to the same leg
  configured without a serving node), but `Ip2Nic` chose its anchor stack from
  the configured cells before the scan; a UE whose NR leg is the anchor is not
  covered.
- With dynamic association to a cell other than the configured one, the
  attachment ledger and the feedback generator are not updated either
  (`BearerManagement::initialize()` notes that it is too early to see the result);
  only the detached start is.

## Radio range and propagation delay

Increase channel-control neighbor range far enough for actual satellite
beacons. The example uses `pMax=100000mW`, `sat=-150dBm` and `alpha=2` on a
2-GHz channel-control carrier. This is a geometric neighbor-discovery setting;
it does not replace NTN path loss or set the gNB's transmit power.

Initial association directly scans eligible Binder base stations and evaluates
RSRP, so it can find a satellite without receiving a range-filtered beacon.
Ongoing received beacons/measurements and handover still need adequate radio
neighbor range. Do not interpret successful initial association as proof of
correct beacon coverage.

Base stations broadcast a separate handover beacon on every configured
carrier at each beacon interval. The beacon's frequency and propagation
delay come from that carrier's channel model. A UE processes only beacons of
the matching technology on its own primary carrier; supporting another
carrier does not make that carrier an additional handover measurement source.
This lets a 2-GHz-only group and a 5-GHz-only group both measure the same
terrestrial and satellite gNBs when both gNBs configure those two carriers.
The gNB's primary carrier need not match every UE group's carrier.

For an NR UE group, configure one `cellularNic.nrChannelModel[0]` and point
its `componentCarrierModule` at the intended descriptor in the network's
`carrierAggregation`. Set `cellularNic.numNrCarriers=1` for each UE and
configure both channel models on each gNB. The
`CarrierGroups` configuration in `simulations/ntn/omnetpp.ini` demonstrates
this mapping with four UEs split between 2 and 5 GHz. Beacon transmission
still requires `enableBeacons`; handover processing requires
`enableHandover` and an eligible target on the UE's carrier.

### Beacon measurements and handover policy

Handover uses the PHY's **band-averaged beacon SINR in dB**, despite the
legacy `Rssi` names in its C++ interface. Initial dynamic cell selection uses
RSRP instead; those initial values are not mixed into the beacon SINR cache.
The connected-mode controller now uses an **A3-inspired policy**, referencing
[TS 38.331 v17.0.0](https://www.etsi.org/deliver/etsi_ts/138300_138399/138331/17.00.00_60/ts_138331v170000p.pdf),
sections 5.5.3.2, 5.5.4.1 and 5.5.4.4 and its Hysteresis IE. The LTE analogue is
[TS 36.331 v17.4.0](https://www.etsi.org/deliver/etsi_ts/136300_136399/136331/17.04.00_60/ts_136331v170400p.pdf),
section 5.5.4.4. This does not implement SSB/CSI-RS measurements, measurement
configuration/report encoding, all RRC event types or a complete standardized
NTN mobility procedure.

| UE connection-control parameter | Default | Meaning |
|---|---|---|
| `handoverHysteresis` | `1dB` | Nonnegative fixed margin, 0..15 dB in 0.5-dB steps |
| `handoverA3Offset` | `0dB` | Separate intentional signed event bias, -15..15 dB in 0.5-dB steps |
| `handoverTimeToTrigger` | `0s` | Entry/leave persistence; nonnegative simulation duration |
| `handoverFilterCoefficient` | `0` | L3-style coefficient k; 0 disables smoothing |
| `handoverMeasurementMaxAge` | `2s` | Maximum age of a received sample; strictly positive |

With no per-cell or frequency biases, the entry comparison is
`neighbour > serving + handoverA3Offset + handoverHysteresis`; leaving uses
`neighbour < serving + handoverA3Offset - handoverHysteresis`.
Equality does not enter or leave. At zero offset, a -5-dB serving cell with
1-dB hysteresis cannot be replaced by a -5.3-dB neighbour; the neighbour must
exceed -4 dB. A negative *configured offset* can intentionally favour a weaker
neighbour; it is distinct from the former accidentally negative hysteresis.
The 1-dB default is a simulator policy choice, not a 3GPP/operator default.

Each UE leg keeps separate, timestamped measurements and entry/leave state
for each cell on its primary carrier. Eligible neighbours are ranked by their
own filtered value, without applying another hysteresis between neighbours;
ties use cell ID order. A pending automatic decision is revalidated before
reporting to the serving base station, so serving recovery or sample expiry
can cancel it. An active event in the hysteresis deadband does not by itself
permit a new automatic handover: the current entry comparison must still
hold. The network retains authority to decline the report or command another
target. This last selection/revalidation rule is model policy, not a 3GPP
requirement to always choose the strongest cell.

TTT is evaluated independently per neighbour against retained, fresh samples.
An entry violation before expiry resets its entry timer; leaving has its own
persistence timer. The existing 10-us deferred decision/DC coordination delay
remains separate from TTT and from the modeled execution latency. It batches
simultaneous arrivals only; the controller does not assume satellite and
ground beacons arrive together. Samples expire by reception time, including
when no further beacon arrives. Set maximum age above the beacon interval
plus reception-delay variation. A missing/stale serving sample blocks normal
comparison; it does not introduce a new radio-link-failure detector.

Filter coefficients are 0..9, 11, 13, 15, 17 and 19. For a coefficient k,
`a = 2^(-k/4)` at the specification's 200-ms reference input interval; other
intervals use `a_dt = 1 - (1-a)^(dt/200ms)` to preserve the time response.
The first sample, or a sample after expiry, initializes the filter. NaN and
infinite values cannot enter the measurement cache. TTT accepts arbitrary
nonnegative durations as a simulation extension; choose a standardized TTT
value when making a standards-based comparison. Filtering and TTT default to
zero so their effects can be introduced and studied separately.

Attachment while detached and recovery from a *measured* serving SINR below
`minRssi` use the strongest fresh candidate above that minimum, bypassing
normal hysteresis/TTT. With no such candidate a measured outage detaches.
Forced DC detachment is also separate and cannot be canceled by ordinary
beacons. These are simulator lifecycle rules, not a full A2/A5/RLF procedure.

The deprecated `hysteresisFactor=0` is accepted as a zero-margin alias;
`-1` means unused. Other values fail initialization with migration guidance:
there is no fixed-dB equivalent of dividing a changing SINR by a factor.
A conflicting zero factor and nonzero explicit margin is also rejected.
Use `**.handoverHysteresis=0dB` for explicit zero-margin experiments, as
`CarrierGroups` does. Existing expected fingerprints were not automatically
re-recorded for this intentional handover behavior change.

### Carrier bandwidth and CQI

Carriers of one cell may have different numbers of bands
(`componentCarrier[i].numBands`), in either order. A UE's CQI report for a
carrier has one entry per band of that carrier: the gNB computes it from that
carrier's own SINR vector, and the AMC keeps a feedback history per carrier of
that carrier's width. (The cell's "primary" carrier in `CellInfo` is the
lowest-frequency one, whatever order the PHY lists its carriers in.) Before
2026-11-01 both were sized by the primary carrier, so a wider secondary carrier
lost its upper bands and a narrower one read past its SINR vector and could stop
the run with `CellInfo::getCellwiseBand ... Selected band [7]`; the
[audit](ntn-tr38811-audit.md#carrier-widths-and-cqi-feedback-2026-11-01) has
the measurements. A per-band report whose length differs from its carrier's is
now an error. This covers the CQI and AMC path, not any other width assumption
of the schedulers.

This is frequency separation for RAN slicing experiments, not complete slice
admission control, scheduler isolation or guaranteed uninterrupted handover.
Data remains governed by the existing carrier schedulers and handover/RLC
procedures. The broad channel-control range is shared discovery machinery;
it does not transmit a beacon at a different frequency or replace the
per-carrier attenuation and flight-time calculations.

`PhyBase::sendUnicast()` and the supplied networks' `LteChannelControl`
broadcast path now ask the carrier model for flight time. NTN links add the
selected geometry's slant range divided by c to data, feedback and beacons;
frame duration remains separate. At 600 km this is 2.001385 ms overhead and
6.443242 ms at 10 degrees. Set `ntnPropagationDelay=false` at both endpoints
for an explicit zero-delay control. Ordinary terrestrial links retain zero
flight time so existing terrestrial comparisons remain reproducible.

The flight calculation uses endpoint positions at emission. It does not solve
receiver interception during flight, add a feeder/backhaul link, or implement
complete NTN protocol adaptations. CQI is still synthesized at the gNB on
feedback arrival, rather than transporting a timestamped UE measurement. RLC
timers and TCP behavior require study-specific validation; adding flight time
alone does not establish realistic operation of every protocol loop.

**Interference timing.** Once any link has a non-zero flight time, or when the
simulation contains carriers with different numerologies,
multi-cell interference is evaluated against the interferers' emissions that
reach the receiver while the evaluated frame is received, instead of the
current/previous-slot occupancy:

- DL data: each other base station's DL band occupancy over
  `[end - T - d_j, end - d_j]`, where `end` is the frame's end of reception,
  `T` its duration and `d_j` the flight time from that base station to the UE.
  The occupancy is the overlap-weighted fraction of that station's per-slot
  allocations, each on air for the slot of the carrier that owns the band: on
  a gNB whose carriers have different numerologies, a carrier with a longer
  slot is scheduled only every few MAC TTIs, and its allocation counts for its
  whole slot.
- UL data: every UL emission at its actual emission time (so UE slot alignment
  counts), shifted by that UE's own flight time to the gNB and weighted by its
  overlap with `[end - T, end]`. When two emissions of one UE overlap the
  reception, their weights are summed and its path loss is evaluated once per
  band, as without flight time, so a path-loss model that draws a random
  number on every call gives both parts the same value.
- CQI keeps the zero-delay convention mapped to time: DL uses the interferer
  slot on air at the UE at the end of the report's emission, UL the emissions
  on air at the gNB at the end of the report's reception.

Single-numerology zero-delay simulations retain the original slot-relative
lookups. Mixed-numerology simulations keep emission histories from carrier
registration and use the timed evaluation even at zero delay, so the shorter
MAC TTI does not erase the longer carrier's occupancy. Every DL lookup maps
the receiver's carrier-local band to the interfering cell's band on that same
carrier frequency. Activity on a different carrier therefore contributes no
co-channel interference. This mapping also applies to the zero-delay lookups.

Previously, with 600 km of flight time and 1 ms slots, a terrestrial UE's DL
interference from a satellite cell came from the satellite's emission two
slots later than the one actually arriving. Interferer positions are taken at
evaluation time. History retention reserves a finite future-delay horizon at
initialization, rather than growing only after a longer delay is observed.
The Binder parameter `interferenceHistoryMaxDelay` controls this contract:

- `-1s` (default): derive a conservative bound from finite future mobility
  regions when a base station can produce a delayed link. A stationary base
  station at or below its NTN altitude threshold cannot do so, even if its
  UE's region is infinite. Such a terrestrial-only, single-numerology network
  keeps no flight history merely because it uses `NtnChannelModel`.
- A finite nonnegative value reserves history from startup for flight times
  no greater than that value. This supports dynamic platforms as well as
  studies whose mobility regions are unbounded. It is a declared simulator
  support limit, not an atmospheric or orbital constant. For example,
  `*.binder.interferenceHistoryMaxDelay = 0.2s` is appropriate only when the
  study has independently bounded every modeled flight time to 0.2 s.

Automatic mode with a potential delayed link and no finite range bound fails
at initialization with an actionable error, also in Cmdenv express mode. The
model never substitutes unlimited history or silently truncates necessary
emissions. Each actual delay is checked against the reservation before use.
Creating a new delayed link after initialization requires an explicit startup
reservation if automatic initialization found no potential delayed link.

The runtime look-back is `2 * maximumDelay + 3 ms`. Ordinary mixed-numerology
terrestrial networks have a 3 ms horizon; infinite UE regions alone do not
make that horizon infinite. Old emissions are pruned after the reserved
look-back, including when no longer needed after a first long-delay query.

These time windows and retention rules are simulator contracts. TR 38.811
v15.4.0 section 6.5.1 describes drop-based coefficient generation, while
table 7.1-1 identifies inter-cell interference concerns; neither specifies
Simu5G's MAC-TTI history bookkeeping. Interference power is averaged linearly over
a reception, with no symbol-level overlap, inter-carrier interference or
timing-advance model. Receptions of background UEs, background-cell
interference and D2D receptions keep the slot-relative lookups.


### Uplink access grants and per-UE resource eligibility

The foreground RAC scheduler applies each UE's usable-band selection to a
fresh copy of the common carrier/cell band mask. It keeps common exclusions
intact and actual occupancy shared in the allocator. Thus a UE restricted to
bands 0..2 cannot prevent another UE from using its own free bands 3..5.
An exhausted or reserved resource remains unavailable. Becoming free does
not override a UE's own carrier configuration or usable-band restrictions.
This fixes an inherited shared LTE/NR scheduler bug; the NTN formulas and
propagation timing are unchanged.

The interpretation follows per-UE scheduling in
[TS 38.300 v18.6.0 sections 10.1 and 10.3](https://www.etsi.org/deliver/etsi_ts/138300_138399/138300/18.06.00_60/ts_138300v180600p.pdf)
and uplink grant handling in
[TS 38.321 v18.6.0 sections 5.1.4 and 6.2.3](https://www.etsi.org/deliver/etsi_ts/138300_138399/138321/18.06.00_60/ts_138321v180600p.pdf).
These specifications do not mandate a particular scheduling algorithm or
immediate service for every requester. The corrected property is isolation
of user-specific eligibility, not a new latency/fairness guarantee or complete
PRACH implementation. `RacBandIsolationLte` and `RacBandIsolationNr` exercise
it independently of propagation calibration. Background UEs remain outside
the study, and other retransmission-mask paths were not changed.

## Slot timing, H-ARQ and uplink with flight time

**UE-local slot timing.** Every MAC acts on its own slot ticks. A real UE
derives its slot timing from the downlink it receives; the NR UE MAC does the
same with `slotAlignment=true` (default, `NrMacUe.ned`): its ticks follow the
serving cell's slot grid shifted by the current flight time `d` plus
`slotAlignmentGuard` (default 10 us). A DL frame then arrives the guard before
the slot that takes it, and the DL delay is whole slots plus `d` plus the
guard. Without it each reception waits for the next boundary of the gNB's own
grid, so 1.7 us of extra flight could cost a whole slot (599.0 km: 7 ms,
599.5 km: 8 ms in `SatelliteLink`; aligned: 7.009267 and 7.010934 ms, i.e.
5 ms + d + 10 us). UL
transmissions leave at the UE's shifted ticks, so a UL round trip takes
ceil((2d + guard) / slot) slots, comparable to NR-NTN's per-UE scheduling
offset. The shift is recomputed every slot (a LEO drifts by tens of ns per
ms); after a handover slots are skipped or stretched as needed. With zero
flight time (terrestrial links, `ntnPropagationDelay=false`) nothing moves and
earlier results are reproduced exactly.

Positions, and so `d`, change only at mobility updates. The guard must exceed
the largest flight-time change between two updates, |range rate| x
`updateInterval` / c: about 2.3 us for a LEO at 10 degrees elevation updated
every 100 ms (1 us then left 49 of 1008 frames late; 10 us none). It must stay
below half a slot. When `d > 0` the UE records `slotAlignmentArrivals`,
`slotAlignmentLateArrivals` (frames that missed their boundary and waited a
slot; warned once) and `slotAlignmentMinLead`. D2D-capable UEs
(`NrMacUeD2D`) keep the cell grid, and the UE's LTE leg (synchronous H-ARQ)
is not shifted.

**H-ARQ processes.** The flight round trip adds to the H-ARQ round trip. One
saturated UE of this NR MAC needs about `6 + floor(2d / slot)` processes
(measured: 6 with no flight time, 10 at 600 km near zenith with 1 ms slots, 31
at 10 degrees with 0.5 ms slots); the NR default of 5 is already one short
without flight time, and with flight time it limits saturated DL throughput
to 44% at zenith. The UE warns once and records `harqProcessesAdvised` and
`servingFlightTimeMax` when its count is lower. 32 is the NR-NTN (Rel-17)
maximum and suffices for 1 ms and 0.5 ms slots down to 10 degrees; 0.25 ms
slots at low elevation would need more (about 57), i.e. disabled H-ARQ
feedback, which is not modeled. The process id indexes the receiver's
processes, so both ends of a link use the same count: the count of the cell.
A base station's `harqProcesses` is the count of its cell; a UE's is the most
processes it supports, and each link of the UE, in both directions, uses the
count of the cell at its other end, also after a handover to a cell with a
different count (the UL process counter of the synchronous LTE MAC runs over
the processes of the serving link). A cell with more processes than its UE
supports is a configuration error when the first H-ARQ buffer of the link is
created (attachment, handover). D2D-capable MACs (sidelink buffers, the base
station's D2D mirror buffers) keep the earlier rule: equal counts at both ends
of every link. A UE supporting more processes than its cell runs exactly as a
UE configured with the cell's count. Set the count on the base-station MAC and
on the NR leg of the UE, not with `**.harqProcesses`, which also reaches the
UE's LTE leg. To compare terrestrial and satellite cells on equal terms, use
the same value on every cell:

```ini
*.gnb*.cellularNic.mac.harqProcesses = 32
*.ue[*].cellularNic.nrMac.harqProcesses = 32
```

Per-cell counts, e.g. the NR terrestrial maximum of 16 on ground cells and the
NR-NTN maximum of 32 on satellites, with UEs supporting 32:

```ini
*.groundGnb*.cellularNic.mac.harqProcesses = 16
*.satellite*.cellularNic.mac.harqProcesses = 32
*.ue[*].cellularNic.nrMac.harqProcesses = 32
```

**RLC reassembly timer.** A H-ARQ retransmission arrives about one flight
round trip plus the H-ARQ processing slots after the transmission it repeats.
When a failed transport block carries RLC segments, the NR RLC UM receiver
moves its reassembly window past them once `t_Reassembly` (default 80 ms)
expires and then discards the late retransmitted segments, as TS 38.322
section 5.2.2.2 specifies; complete SDUs bypass the window. Keep
`t_Reassembly` above about `maxHarqRtx` x (2d + processing): the 600-km
examples need about 60 ms at 10 degrees with 1-ms slots and keep the default,
but a GEO probe lost 14 of 300 packets mid-run with 80 ms and none with 1 s.
A GEO round trip exceeds the largest TS 38.331 value (200 ms); Rel-17 NTN can
disable H-ARQ feedback instead, which is not modeled (see the audit).

**UL data with every process busy.** A UE given a UL grant while none of its
processes is free used to take SDUs from RLC, build the PDU and discard it for
lack of a process -- data lost for good on RLC UM, and a BSR-only PDU lost its
report. This is an inherited shared-code defect, also reached on terrestrial
cells by a saturated UL UE with 5 processes; flight time makes it frequent. The
UE now leaves the data queued and the BSR pending, and the NR gNB no longer
grants new data to a UE whose receive processes are all occupied. The gNB's
view still lags the processes in flight, so with too few processes grants can
go unused; the remedy is the process count above.

**Uplink buffer status reports.** With the UE MAC default
`periodicBsrTimer=0s` (infinity) a BSR is triggered only by a won RAC. The gNB
drains its view of the UE backlog as it grants it, so data that arrived after
the report waits for the next RAC exchange: RAC, response, the RAC grant that
carries the BSR, then the grant for the data, i.e. at least four flight times
plus the H-ARQ round trips of a failed BSR transmission. The NTN examples set
`*.ue[*].cellularNic.nrMac.periodicBsrTimer = 10ms` (sf10, the default MAC
cell group value of TS 38.331 9.2.2): the Periodic BSR of TS 38.321 5.4.5 then
reports such data in the next new transmission. It requests no grant itself,
and it also reports data that grants already in flight will carry, so the gNB
can over-grant (in one 2 s run with 0.5 ms slots, grants that carried nothing
rose from 6 to 30). In a scratch study (one UE, 100-byte UL CBR every 20 ms,
32 H-ARQ processes, `slotAlignment=true`, 6 runs each) the mean UL delay with
flight time fell from 128 ms to 67 ms with 1 ms slots and from 58 ms to 52 ms
with 0.5 ms slots at 10 degrees elevation
(UL SNR -10 dB, CQI 1, about 90% error on a first transmission of 14 RBs), and
from 31 ms to 24 ms near zenith with 1 ms slots. The setting also changes
zero-flight-time results (41 ms to 32 ms in the 1 ms, 10-degree case) and
terrestrial UL results, so the MAC default stays infinity for compatibility.
The TS 38.321 and TS 38.331 values were taken from the Rel-19 text and have not
been checked against a Rel-15 copy.

A second, inherited mechanism remains. Simu5G grants carry no H-ARQ process
number, unlike an NR uplink DCI, and the NR UE MAC spends any uplink grant on a
pending retransmission first. With flight time the RAC grant often arrives
together with the NACKs of the previous burst; it then carries a
retransmission instead of the BSR, and the report waits for another RAC
exchange. In single 2 s runs of the same study this happened after 23 of 47
won RACs with 1 ms slots and after 16 of 97 with 0.5 ms slots at 10 degrees,
and after none with zero flight time; with the 10 ms periodic BSR it happened
after 8 of 48 and 5 of 115. Simply giving the pending BSR precedence over the
retransmission is not a remedy: in a scratch test without slot alignment it
raised the mean UL delay from 129 ms to 309 ms (1 ms slots, 10 degrees, no
periodic BSR). A remedy needs grants bound to H-ARQ processes and is outside
this change.

## Validation and scope

Build matching Simu5G/INET modes after sourcing their environments. Selected
tests from `tests/unit` are:

```sh
MODE=debug ./runtest NtnDopplerPhase.test NtnDopplerSpeed.test Tr38811PathLoss.test \
    UePeriodicBsr.test
```

See [the unit-test README](../tests/unit/README) for prerequisites and the
reference-script convention. The Doppler tests separately validate current
runtime mode selection and signed derivatives of all three range functions;
the hybrid compatibility mode intentionally uses a different runtime Doppler rule.
NtnDopplerSpeed also checks the spherical radial speed of a static UE against
the satellite Doppler formula of TR 38.811 sections 6.7.1 and 6.9.2.
UePeriodicBsr checks the UE MAC's periodicBSR-Timer on stub modules: the
period in whole TTIs, no run before the first report, expiry after exactly its
length, restart by every generated BSR, and the 0s default never triggering.

From `tests/module`, run:

```sh
MODE=debug ./runtest NtnLosConsistency.test NtnRuntime.test \
    NtnInconsistentParameters.test NtnInconsistentPropagationDelay.test \
    NtnTcpDelivery.test NtnTcpFading.test \
    NtnSlotAlignment.test NtnSlotAlignmentGuard.test \
    NtnInterferenceTiming.test NtnInterferenceMixedNumerology.test \
    NtnLinkWithoutUeId.test NtnAnisotropicPlatformUeFirst.test \
    HarqProcessMismatch.test UlHarqNoFreeProcess.test TerrestrialDoppler.test \
    MultiCarrierBeacons.test
```

These assert dynamic LOS consistency through movement/elevation redraws in
both evaluation orders, endpoint-aware DL/UL and interference gains, a shared
shadow deviate and 4096-draw Urban LOS marginal check, fading/phase sharing,
mobility-to-Doppler wiring, actual DL/UL-feedback/broadcast arrival times,
zenith/10-degree delay, default policy and configuration rejection. They do
not calibrate temporal correlation, state durations or a complete NTN channel.
TerrestrialDoppler drives a terrestrial UE at 10 m/s, heading 30 degrees, with
100-ms mobility updates and 1-ms evaluations. It requires the gNB's DL CQI and
the UE's reception to have the Jakes phase `(fc / c) D(t)` of the independently
computed displacement, the reported speed, equal fading that changes at every
evaluation, and shadowing redrawn only after 2.5 m of reported travel. It also
records the position-history speeds of the compatibility mode.
The TCP regressions additionally complete a real 50,000-byte transfer with
service-link flight time enabled, without and with shadowing and Jakes
fading on a moving UE. The slot-timing tests check the recorded flight time
against the independent spherical range, a DL delay of whole slots plus flight
time plus guard, the H-ARQ advice, and that a guard below the position-update
jump of a low-elevation pass is reported while the default one is not. The
interference-timing tests (two satellites 600 km up, 400 km apart, one UE
each, DL and UL traffic in both cells) compare every DL and UL interference
term, its window and overlap weight, and the recorded SINRs with an
independent calculation from the configured geometry and TR 38.811 eq. 6.6-2,
with 1 ms frames also when the gNBs have a second, 0.5 ms carrier; they
require fractional weights, which the slot-relative lookups cannot produce.
NtnLinkWithoutUeId evaluates links without a UE identity, whose LOS and
shadowing state stays in the evaluating model, and
NtnAnisotropicPlatformUeFirst requires an ANISOTROPIC platform to be rejected
at initialization also when the UEs precede it. The H-ARQ tests reject unequal
process counts and require that a saturated UL UE never discards a PDU for
lack of a process.

MultiCarrierBeacons observes actual 2- and 5-GHz broadcasts from a terrestrial
cell and a 600-km satellite. Two UEs each support only one carrier; a third
supports both with 5 GHz primary. The regression requires only own-primary
beacons to reach the measurement path, checks satellite flight time against
an independent spherical calculation, and requires real beacon-driven
ground-to-satellite-to-ground handovers with CBR delivery in each stable
serving epoch. It does not inject a handover command or require lossless
delivery during the transition itself.

The current study excludes background UEs. Known background-only limitations
are recorded in the audit rather than silently expanding this implementation.
The model also omits UE antenna patterns, multi-beam satellite layouts (it has
only the optional section-6.4.1 pattern of one nadir beam per platform),
polarization/Faraday
rotation, a full ECEF orbit model, feeder links and full NTN PHY/protocol
adaptations. Passing the formula tests and demonstrations does not establish
complete TR 38.811 compliance or statistical calibration.

The 2026-10-31 regressions add default-eight-process LTE NTN uplink delivery,
released-link MAC state and stale-control handling, reported-path shadowing,
second-carrier DL interference at zero/nonzero delay with matching/different
neighbor frequencies, mixed-numerology zero-delay evaluation, and history
retention before a later first use of a longer propagation delay. These are
correctness checks for the exercised cases; multiple simultaneous PDU
sessions remain an explicit expected failure in the separate module test.
