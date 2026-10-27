# NTN channel model guide

`NtnChannelModel` supports networks containing both terrestrial base stations
and satellite platforms. It implements the large-scale terms of **3GPP
TR 38.811 v15.4.0 (2020-09), section 6.6**, together with a satellite radial-speed
extension to the existing Simu5G Jakes fading. It is not the complete 38.811
fast-fading, antenna, propagation-delay or link-level model.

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

The platform PHY must use `txDirection = "OMNI"`. This avoids applying the
terrestrial sector pattern to a satellite. Here OMNI means that the model uses
a constant configured satellite gain, not that a real satellite has an
isotropic antenna. The implementation rejects a satellite with the terrestrial
anisotropic pattern and rejects ordinary peers that lack `NtnChannelModel` on
the carrier. Those checks do not verify matching numerical parameters.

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
propagation loss: the NTN attenuation is corrected so that the shared link
budget effectively applies `antennaGainSatellite + antennaGainUeSatellite`
instead of terrestrial gains. Consequently, the final `getAttenuation()` value
includes a gain correction and should not be interpreted as pure path loss.

Use matching propagation and gain settings at both endpoints on a carrier.
The shared link-budget and interference paths assume consistent gain
parameters; independently setting a different satellite gain on only one peer
does not reliably describe a different physical antenna.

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

At 600 km altitude, physical orbital speed 7.5 km/s corresponds to roughly
6.85 km/s in the playground. Conversely, the example's 7.5 km/s playground
speed maps to approximately 8.21 km/s physical tangential speed. Linear motion
is an illustrative pass, not an ephemeris or orbital-dynamics model. General
2D playground motion is only a local distance mapping: arbitrary changing
azimuth does not preserve a global surface-speed norm.

## LOS, shadowing and fast fading

`ntnLos` independently controls satellite LOS:

- `dynamic`: draw from table 6.6.1-1 on first use and after the configured UE
  movement or satellite elevation change.
- `los`: fixed LOS; useful for a deterministic link budget and the satellite
  LOS operation assumed in section 7.1.
- `nlos`: fixed NLOS; useful for controlled sensitivity studies.

Terrestrial `dynamicLos` and `fixedLos` do not select satellite LOS.
Table values are taken at the nearest 10-degree reference angle by default.
An exact midpoint selects the higher angle. Optional interpolation is a
compatibility extension. The tropospheric table reuses this same lookup rule;
the report does not separately prescribe its between-row interpolation rule.

NTN state is keyed by `(UE, platform)`. Shadowing uses a standardized normal
deviate multiplied by the current sigma, avoiding an incorrectly scaled
marginal distribution as sigma changes. Its temporal evolution follows the
base Simu5G UE-movement rule. The moving-platform LOS redraw rule and this
temporal shadowing process are implementation choices; section 6.5.1 describes
drop-based simulations and does not validate these time-series rules.

Current DL CQI and UE reception share the UE's shadowing deviate and Jakes
realization but draw LOS state in separate model instances. Dynamic LOS can
therefore produce inconsistent CL/sigma for the same downlink. A fixed
`ntnLos` avoids that particular inconsistency; it does not add a full LMS model.

Fast fading remains Simu5G's Jakes/Rayleigh implementation. It does not provide
the report's ITU two-state/Loo/Rician model, NTN geometry-based stochastic
cluster parameters or NTN-CDL/TDL profiles. `satelliteDoppler = true` supplies
the paper's radial relative speed to Jakes; false retains the base UE-speed
input. Neither setting adds carrier tracking, compensation or ICI. The
inherited phase expression also lacks integration of time-varying Doppler.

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
| `ntnLos` | `dynamic` | Satellite LOS selection, separate from terrestrial LOS settings. |
| `ntnGeometry` | `spherical` | Coordinate-to-Earth mapping described above. |
| `interpolateElevationTables` | false | Optional linear interpolation instead of nearest reference angle. |
| `scintillationLoss` | true | Enable the selected deterministic scintillation baseline. |
| `equatorialIonosphericScintillation` | false | Enable equatorial ionospheric baseline below 6 GHz. |
| `zenithAtmosphericAttenuation` | 0 dB | External gas-loss input; zero disables the term. |
| `losElevationDecorrelation` | 10 degrees | Elevation change since the last LOS draw that triggers a redraw. |
| `antennaGainSatellite` | 25 dBi | Constant platform gain. |
| `antennaGainUeSatellite` | 5 dBi | Constant UE gain toward a satellite. |
| `minElevationAngle` | 10 degrees | Links below this elevation return 999 dB attenuation. |
| `maxSatelliteSlantDistance` | -1 m | Optional range cutoff; negative disables it. |
| `satelliteDoppler` | true | Replace satellite Jakes speed using the geometry-specific radial speed. |
| `terrestrialMaxDistance` | -1 m | Optional terrestrial 3D cutoff; negative disables it. |

Inherited settings include `shadowing=true`, `correlationDistance=50m`,
`fading=true`, `fadingType="JAKES"`, `numFadingPaths=6`, `delayRms=363ns`,
noise figures, cable loss and interference controls. Consult the NED declaration
for the exact inherited parameter spellings. None of those generic defaults
constitutes NTN delay-spread or fading calibration.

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

The active PHY unicast path and the supplied networks' `LteChannelControl`
broadcast path both specify zero radio propagation delay. A generic
`ChannelControl` distance/c calculation exists elsewhere but is not the active
NTN path. Thus a 600-km satellite currently adds no approximately 2-ms
overhead radio propagation delay. Latency, TCP and feedback-loop conclusions
need this limitation considered explicitly.

## Validation and scope

Build matching Simu5G/INET modes after sourcing their environments. Selected
tests from `tests/unit` are:

```sh
MODE=debug ./runtest NtnDopplerSpeed.test Tr38811PathLoss.test
```

See [the unit-test README](../tests/unit/README) for prerequisites and the
reference-script convention. The Doppler tests separately validate current
runtime mode selection and signed derivatives of all three range functions;
the legacy mode intentionally uses a different runtime Doppler rule.

The current study excludes background UEs. Known background-only limitations
are recorded in the audit rather than silently expanding this implementation.
The model also omits satellite/UE antenna patterns, polarization/Faraday
rotation, a full ECEF orbit model, feeder links and full NTN PHY/protocol
adaptations. Passing the formula tests and demonstrations does not establish
complete TR 38.811 compliance or statistical calibration.
