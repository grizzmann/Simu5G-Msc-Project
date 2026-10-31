> Historical baseline: this document describes the pre-fix snapshot preserved
> in commit `3341362`. Statements about "current" behavior below refer to that
> snapshot. See [the current audit](ntn-tr38811-audit.md) for implemented fixes,
> fresh verification and remaining limitations.

# TR 38.811 implementation audit

Review date: **2026-10-25**. Reference: **3GPP TR 38.811 v15.4.0
(2020-09), Study on New Radio to support non-terrestrial networks**.

The large-scale attenuation implementation is substantially correct for valid
outdoor satellite links. All **198 implemented table entries** checked against
the supplied Word report match. The default spherical distance/elevation and
its corrected instantaneous Doppler range rate are consistent. This does not
establish a complete TR 38.811 channel implementation: the code retains generic
Simu5G fading and omits several material physical/channel components.

The most consequential findings for ordinary UEs are **independent LOS state
at downlink CQI and reception**, **zero radio propagation delay**, **generic
fast fading rather than the report's NTN models**, and **incorrect phase
accumulation when Doppler varies with time**. Ka operation additionally needs
the mandatory gas-absorption input. Background UEs are explicitly excluded
from the current study and are not an implementation priority in this audit.

Contents:

1. [Scope and references](#1-scope-references-and-interpretation)
2. [Implementation ownership and evaluation sequence](#2-implementation-ownership-and-evaluation-sequence)
3. [Complete chapter-6 traceability matrix](#3-complete-chapter-6-traceability-matrix)
4. [Deployment, environment and coordinates](#4-deployment-environment-and-coordinate-assumptions)
5. [LOS probability](#5-section-661-los-probability-in-detail)
6. [Path loss, clutter and shadowing](#6-section-662-path-loss-clutter-and-shadowing)
7. [Penetration and atmosphere](#7-sections-663-665-penetration-and-atmosphere)
8. [Scintillation](#8-every-scintillation-subsection-in-section-666)
9. [Antennas, beams and polarization](#9-antennas-beams-polarization-and-faraday-rotation)
10. [Methodology, fast fading and Doppler](#10-methodology-fast-fading-and-doppler-beyond-the-scalar-formula)
11. [Runtime consistency and reproduced defects](#11-runtime-consistency-and-reproduced-defects)
12. [Propagation delay](#12-propagation-delay-and-network-level-realism)
13. [Interference and excluded background paths](#13-interference-and-excluded-background-paths)
14. [Parameter and API validation](#14-parameter-and-api-validation-assessment)
15. [Verification evidence and gaps](#15-current-verification-evidence-and-gaps)
16. [Improvement priorities and acceptance criteria](#16-improvement-priorities-and-acceptance-criteria)
17. [Documentation and snapshot identity](#17-documentation-changes-and-snapshot-identity)

## 1. Scope, references and interpretation

This is an audit of the **current working tree**, including uncommitted
changes, rather than HEAD alone. HEAD is `f23b276`; the supplied default
Simu5G baseline is `main` at `d9fd832`. Existing production/test/configuration
changes were preserved. This review added documentation and agent guidance;
it did not fix production defects found during the review.

Sources:

1. The supplied `38811-f40.doc`, whose metadata and content identify the exact
   revision above. Its SHA-256 is
   `88fa9b28cc982a93affc40ec207bf17cfc25a83113c64ac2e3681532880620d6`.
2. Pradhan and Dawadi, *Evaluation of integrated framework for terrestrial-LEO
   5G networks with new radio dual connectivity*, Discover Networks 2:24
   (2026), section 3.2.5, equations 13-14,
   [DOI 10.1007/s44354-026-00039-w](https://doi.org/10.1007/s44354-026-00039-w).
   This is the requested satellite Doppler extension, not a replacement
   definition of the whole 3GPP channel.
3. The current C++, NED, example INI, test/reference scripts and actual PHY
   transmission paths listed below.

Every subsection of channel-model chapter 6 is assessed below. Chapters 4-5
provide deployment/orbit/delay context; selected chapter-7 implications are
identified where relevant. This is not an audit of every MAC/RRC adaptation
discussed in chapter 7 or a certification of the complete 3GPP report.

The source Word file contains embedded equations and drawings. Readable
text/table extraction was used together with inspection of embedded equation
streams for the atmospheric reference values. A plain-text extraction alone
does not expose every equation or figure. All tabulated values implemented in
the C++ were independently compared with the supplied source. The 1.1-dB
ionospheric P3 reference is consistent with the stated baseline and yields
2.2 dB at 2 GHz, but the plotted P3 curve was not independently re-digitized.
No statistical channel-distribution calibration or independent measurement
campaign was performed.

Status terms:

| Status | Meaning |
|---|---|
| Correct | Implemented arithmetic/table/routing matches the cited source within the declared inputs and scope. |
| Partial | A valid component exists, but a material required input or wider channel feature is absent. |
| Missing | The cited channel component is not implemented. This may be outside the current study. |
| Custom | An explicit simulation/compatibility convention, not a report-prescribed algorithm. |
| Defect | A reproducible inconsistency in an active supported path, rather than simply an omitted optional feature. |
| Not applicable | Context, an alternative not selected, or a feature outside outdoor satellite scope. |

## 2. Implementation ownership and evaluation sequence

| File | Responsibility |
|---|---|
| [Tr38811PathLossModel.cc](../src/simu5g/stack/phy/channelmodel/Tr38811PathLossModel.cc) and [.h](../src/simu5g/stack/phy/channelmodel/Tr38811PathLossModel.h) | Tables, geometry, signed range derivatives and deterministic large-scale terms. |
| [NtnChannelModel.cc](../src/simu5g/stack/phy/channelmodel/NtnChannelModel.cc), [.h](../src/simu5g/stack/phy/channelmodel/NtnChannelModel.h), [.ned](../src/simu5g/stack/phy/channelmodel/NtnChannelModel.ned) | NTN selection, LOS/shadow state, gains, coverage, endpoint checks and satellite Doppler. |
| [StochasticChannelModel.cc](../src/simu5g/stack/phy/channelmodel/StochasticChannelModel.cc) and [.ned](../src/simu5g/stack/phy/channelmodel/StochasticChannelModel.ned) | Shared RSRP/SINR, Jakes/Rayleigh fading, interference, receiver noise and reception decisions. |
| [ChannelModelBase.h](../src/simu5g/stack/phy/channelmodel/ChannelModelBase.h) | RadioLink and canonical endpoint-pair LinkKey interfaces. |
| [PhyBase.cc](../src/simu5g/stack/phy/PhyBase.cc) | Actual unicast/broadcast transmission. |
| [PhyUe.cc](../src/simu5g/stack/phy/PhyUe.cc), [PhyEnb.cc](../src/simu5g/stack/phy/PhyEnb.cc) | Initial candidate scan, feedback and base-station beacon operations. |
| [LteChannelControl.cc](../src/simu5g/world/radio/LteChannelControl.cc) | Broadcast neighbor filtering and actual broadcast delivery. |
| [NTN examples](../simulations/ntn/omnetpp.ini) | A deterministic link and an illustrative mixed terrestrial/LEO pass. |
| [Path-loss unit test](../tests/unit/Tr38811PathLoss.test), [Doppler unit test](../tests/unit/NtnDopplerSpeed.test), [reference script](../tests/unit/pathloss_reference.py) | Formula, table, geometry and Doppler regression checks. |

The ordinary desired-signal path performs these operations:

1. Base initialization selects the terrestrial strategy and carrier parameters.
2. NTN initialization parses scenario/band/geometry, creates its separate
   `ntnPathLoss_`, reads coverage/gain/LOS controls and, when `satelliteDoppler`
   is enabled, subscribes to mobility.
3. The final initialization stage refreshes initial mobility velocities when
   satellite Doppler is enabled.
4. `linkFor()` identifies UE and base-station roles from direction/frame type.
5. If base-station `z > satelliteAltitudeThreshold`, the state key includes the
   UE and platform; otherwise the inherited terrestrial behavior is used.
6. `getRSRP()` obtains speed before attenuation updates position history.
7. Satellite `computeFadingSpeed()` uses the geometry-specific radial speed;
   terrestrial links and `satelliteDoppler=false` retain UE speed.
8. `getNtnAttenuation()` resolves/checks peer types and computes geometry.
9. Coverage filtering occurs before drawing LOS, shadowing or evaluating gas
   absorption at unsupported low elevation.
10. The local model draws or retains LOS; the deterministic sum is evaluated.
11. Shadowing, if enabled for an ordinary UE, adds `sigma * z`.
12. A gain-difference correction makes the shared budget apply the NTN gains.
13. Position/correlation histories are updated.
14. Shared Jakes/Rayleigh fading is added to received power if enabled.
15. Shared noise and optional interference form the per-band SINR.
16. Existing feedback/reception machinery maps SINR to CQI/BLER outcomes.

Correct operation of steps 1-16 does not imply that all their physical models
come from TR 38.811. In particular, steps 14-16 largely retain Simu5G behavior.

## 3. Complete chapter-6 traceability matrix

| Report clause | Current assessment | Main consequence |
|---|---|---|
| 6.1.1 Existing channel work | Context | Referencing ITU models does not mean their complete algorithms are implemented. |
| 6.1.2 User environments | Correct outdoor satellite subset; partial HAPS/open preset | Four table environments; satellite indoor loss excluded; no named Open/AWGN preset. |
| 6.1.3 Objectives | Partial | Actual fc and mobility inputs are used; full frequency/speed-range validation is absent. |
| 6.2 Satellite/cellular differences | Partial | Distinct large-scale route; no complete platform/terminal angular-scattering model. |
| 6.3 Coordinates | Correct local spherical surrogate; custom mapping | No global ECEF/orbital implementation; speed and altitude interpretation matter. |
| 6.4.1 Platform antenna | Missing pattern; correct constant-gain bookkeeping | No Bessel beam, sidelobes, aperture/boresight or HAPS panel alternative. |
| 6.4.2 UE antenna | Missing pattern/polarization | A scalar UE gain does not represent the specified arrays/dipoles/VSAT polarization. |
| 6.5.1 System methodology | Partial/custom | Large-scale subset and temporal extensions do not implement the full coefficient pipeline. |
| 6.5.2 Link methodology | Missing dedicated link model | No reference NTN CDL/TDL. |
| 6.6.1 LOS probability | Correct tables/lookup; defect in DL state sharing | Correct marginal probability does not ensure one downlink realization. |
| 6.6.2 Path loss/SF | Correct valid-domain large-scale arithmetic | Correlated channel realization and full LMS model remain separate. |
| 6.6.3 O2I | Not applicable to outdoor satellites; missing indoor HAPS | NTN ignores insideBuilding. |
| 6.6.4 Gas absorption | Correct angular scaling; partial/default Ka omission | P.676 zenith input is external and zero by default. |
| 6.6.5 Rain/cloud | Correct clear-sky baseline | Location-specific weather alternatives are optional omissions. |
| 6.6.6 Scintillation | Correct deterministic baseline subset | No full stochastic phase/amplitude scintillation process. |
| 6.6.6.1 Ionospheric overview | Partial physical detail | Baseline scalar margin, not the full ionosphere. |
| 6.6.6.1.1 Indices | Not explicitly modeled | S4/regime/time-series generation absent; not needed for the chosen fixed margin. |
| 6.6.6.1.2 Location dependence | Correct configurable baseline gate | No automatic geomagnetic latitude/geolocation. |
| 6.6.6.1.3 Frequency scaling | Correct baseline power-law use | No independent multifrequency stochastic correlation model. |
| 6.6.6.1.4 Ionospheric loss | Correct formula/baseline interpretation; graph-trace caveat | 2.2 dB at 2 GHz in equatorial spaceborne case. |
| 6.6.6.2 Tropospheric overview | Partial physical detail | Fixed reference margin rather than general atmospheric process. |
| 6.6.6.2.1 Tropospheric loss | Correct stated system baseline | Exact nine-row reference table; between-row lookup convention documented. |
| 6.7 Fast-fading choice | Missing report model-selection/calibration | Generic Jakes is neither specified NTN alternative. |
| 6.7.1 Flat fading | Missing ITU two-state/Loo/Rician | No state-duration distributions, K-factor or direct-path component. |
| 6.7.2 Frequency-selective fading | Missing NTN GSCM parameterization | Fixed generic delays/angles replace the scenario/elevation cluster model. |
| 6.8.1 Time-varying Doppler | Partial; inherited phase limitation | Correct instantaneous spherical magnitude is not accumulated phase. |
| 6.8.2 Faraday rotation | Missing | No polarization rotation/mismatch modeling. |
| 6.9 Link-level profiles | Missing | No dedicated profile generation/filtering. |
| 6.9.1 CDL | Missing NTN-CDL-A/B/C/D | Cluster delays, powers, directions, XPR and scaling not reproduced. |
| 6.9.2 TDL | Missing NTN-TDL-A/B/C/D | No profile-specific taps, LOS Rice tap or common satellite shift on all taps. |
| 6.10 Calibration | Partial numerical validation only | Formula tests and fingerprints are not statistical channel calibration. |
| 6.10.1 Deployment feature matrix | Partial | Multiple mandatory model features absent; Ka gas requires manual input. |

## 4. Deployment, environment and coordinate assumptions

### 4.1 Sections 6.1.1-6.1.3

Section 6.1.1 identifies ITU-R P.681/P.618 as relevant existing work. It is
context, not a separate runnable algorithm. The code's table use does not
implement the complete ITU LMS or weather models by implication.

Section 6.1.2 considers outdoor satellite terminals. Excluding building-entry
loss for those links is appropriate. HAPS can serve indoor terminals; that
case is unsupported even if the inherited `insideBuilding` parameter is true,
because the NTN model is initialized with `insideBuilding=false` and omits
`PL_e`. No warning rejects an indoor satellite configuration; it is simply
evaluated as outdoor. This is an input assumption to document.

The four named NTN environments are DenseUrban, Urban, Suburban and Rural.
Suburban and Rural correctly share the section-6.6 tables. An Open environment
with AWGN is described in the report but has no named preset. Fixed LOS with
shadowing/fading disabled can produce an AWGN-style large-scale budget; it
must be configured explicitly and still retains any selected deterministic
gas/scintillation margins.

Section 6.1.3 targets 0.5-100 GHz, particularly below 6 GHz and around 20/30 GHz
Ka operation, and UE speeds up to 1000 km/h for satellite or about 500 km/h
for HAPS. The implementation uses the actual frequency in FSPL and actual
mobility velocities numerically. It neither enforces those study domains nor
validates every frequency/speed in them. Applying a formula numerically is
not validation of its empirical tables outside their intended environments.

### 4.2 Frequency and carrier selection

`ntnFrequencyBand="auto"` uses S tables below 6 GHz and Ka tables at/above
6 GHz. An explicit S or Ka setting overrides it. This is a documented table
selection convention, not a physical declaration that 6 GHz is Ka-band.
For example, using Ka clutter parameters at 8 GHz is extrapolation under
this convention, not an independently tabulated 8-GHz model.

A channel instance has one `carrierFrequencyHz_`, used by both its DL and UL
calculations. The report's approximately 20-GHz DL/30-GHz UL pairing is not
selected automatically from direction. Dedicated paired-frequency NTN
configuration and validation are absent from the supplied examples; a single
20-GHz channel instance should not be described as automatically modeling
30-GHz uplink. Explicit architecture/carrier support is required before
claiming that deployment.

### 4.3 Section 6.2 physical differences

The report emphasizes scattering near the terminal and very small departure
angular spread from a distant platform. The separate NTN large-scale route
correctly avoids applying a terrestrial macrocell path-loss law to a satellite.
The scalar channel and generic Jakes arrival-angle construction do not
implement the report's full directional scattering geometry. This matters
especially when interpreting satellite Doppler as common shift versus spread.

### 4.4 Section 6.3 coordinates and current geometry modes

The report defines ECEF coordinates on a true sphere with `R=6371 km`. The
implementation uses that exact radius, but not ECEF coordinates. It derives
`s=hypot(bs.x-ue.x, bs.y-ue.y)` and `h=bs.z-ue.z`, then maps the two scalar
distances onto a local two-point sphere.

For default spherical mode, `gamma=s/R` and

```text
vertical   = h cos(gamma) - 2 R sin²(gamma/2)
horizontal = (R+h) sin(gamma)
alpha      = atan2(vertical, horizontal)
d          = sqrt(R² sin²(alpha) + h² + 2Rh) - R sin(alpha)
```

These equations are consistent for valid positive altitude and a principal
surface separation. The half-angle form avoids subtracting nearly equal
Earth-radius terms when finding the vertical component. For numerical
comparison an independent equivalent distance is

```text
d² = h² + 4 R (R+h) sin²(s/(2R))
```

The terminal is placed on the reference surface with `h` equal to endpoint
height difference. This is not the general geodetic calculation using
separate Earth-centered radii for an airborne UE and a satellite. It is a
reasonable declared surface-terminal abstraction, but it needs improvement
for accurate aircraft-altitude or global constellation work.

`flat` is a consistent local Euclidean approximation, without a spherical
horizon. `flatElevationSphericalRange` is explicitly mixed: it computes flat
elevation, then equation 6.6-3 range. Its runtime Doppler deliberately uses
the flat vector projection, preserving legacy behavior. It is neither a
consistent spherical nor Euclidean physical geometry except at zenith.
Its separate `slantRangeRate()` derivative is correct as a mathematical
derivative but is not used as its production Doppler policy.

There is no check that `s <= pi*R`, nor a global coordinate/orbit transform.
Extremely large flat separations can wrap trigonometric geometry: at about
38,269.281 km separation and 600-km height, the current `atan2` can return
about 170 degrees instead of a valid 10-degree elevation. Coverage then
accepts it and tables clamp to their 90-degree row. This is outside the
small supplied playground and is a configuration-domain robustness gap.
Do not feed arbitrary ECEF x/y/z values directly into this model.

### 4.5 Corrected spherical Doppler and speed interpretation

Let `sDot` be the rate of horizontal separation and `hDot` the rate of height
difference, both from the relative mobility velocity. Current spherical
radial magnitude is `abs(dDot)` with

```text
dDot = ((R+h) sin(s/R) sDot
        + (h + 2R sin²(s/(2R))) hDot) / d
```

This is the derivative of the same spherical range used for path loss. It
includes vertical motion, is zero for transverse motion at exact zenith,
and reduces to `abs(hDot)` for pure vertical range change there. Equal endpoint
velocities yield zero. The previous default flat/spherical mismatch is fixed;
it must not be listed as an unresolved default defect.

For a constant-height great-circle pass over a fixed UE, horizontal playground
speed maps to subpoint surface speed. Physical orbital tangential speed is larger by
`(R+h)/R`. At 600 km, 7500 m/s playground speed maps to approximately
8206 m/s tangential speed; a target orbital speed of 7500 m/s corresponds to
about 6854 m/s playground speed. The example retains 7500 m/s playground
speed and now documents this approximation for its illustrative local pass.
Arbitrary changing azimuth adds mapping effects: a generic 2D playground
speed norm is not an exact global surface-speed norm. No gravitational orbit,
Earth rotation, ephemeris or exact constellation geometry is generated.

## 5. Section 6.6.1 LOS probability in detail

All 27 probabilities match table 6.6.1-1. The following numbers are
probabilities, not percentages:

| Elevation | Dense urban | Urban | Suburban/rural |
|---|---:|---:|---:|
| 10 | 0.282 | 0.246 | 0.782 |
| 20 | 0.331 | 0.386 | 0.869 |
| 30 | 0.398 | 0.493 | 0.919 |
| 40 | 0.468 | 0.613 | 0.929 |
| 50 | 0.537 | 0.726 | 0.935 |
| 60 | 0.612 | 0.805 | 0.940 |
| 70 | 0.738 | 0.919 | 0.949 |
| 80 | 0.820 | 0.968 | 0.952 |
| 90 | 0.981 | 0.992 | 0.998 |

`tableIndex()` selects the correct environment. `lookup()` defaults to the
nearest row, as explicitly prescribed for LOS. An exact midpoint uses the
higher angle; the report does not specify a tie-breaking rule, so this is a
reasonable declared convention. At 15 degrees in Urban, default lookup is
0.386, not the interpolated value 0.316. Values outside 10-90 degrees clamp
to an endpoint; the owning channel normally filters below its 10-degree
minimum first. Lowering `minElevationAngle` below 10 degrees deliberately
uses this extrapolation and is not new empirical data.

`interpolateElevationTables=true` changes the default prescribed nearest-row
rule to linear interpolation. This is an optional compatibility extension,
not the report baseline. The default false is correct.

`ntnLos` is independent of terrestrial `dynamicLos/fixedLos`. It supports
dynamic, fixed LOS and fixed NLOS. Fixed LOS is a valid explicit study choice
and matches the LOS operation assumption in section 7.1; fixed NLOS is useful
for controlled sensitivity tests. Dynamic mode samples a uniform variate
against the selected probability correctly.

The moving-platform redraw policy is custom: first use, UE movement greater
than `correlationDistance` or elevation change greater than
`losElevationDecorrelation` since the previous draw. The default 10-degree
redraw interval is not an ITU semi-Markov state-duration model. Between
redraws, the persistent state need not have the instantaneous marginal
probability of a freshly dropped UE at its new elevation. Section 6.5.1
does not prescribe a continuous moving-platform LOS algorithm here.

The important active defect is not the probability table: the two downlink
evaluators can independently realize this state. Section 11.1 gives a
reproduction and improvement criteria.

## 6. Section 6.6.2 path loss, clutter and shadowing

### 6.1 Equations, decomposition and units

The implemented decomposition matches equations 6.6-1 through 6.6-4:

```text
PL   = PL_b + PL_g + PL_s + PL_e
PL_b = FSPL + SF + CL
FSPL = 32.45 + 20 log10(fc_GHz) + 20 log10(d_m)
```

`Tr38811PathLossModel::pathLoss()` returns the deterministic sum
`FSPL + CL + PL_g + PL_s`. The owning NTN model adds `SF`. `PL_e` is excluded
for outdoor satellite operation. Splitting SF from the stateless formula is
correct and does not omit or double-count it. Gains are applied through a
separate correction and are not physical propagation loss.

The carrier log uses GHz and range uses metres, so the 32.45 constant is
correct. The propagation loss is a power loss in dB. SF is normal with zero
mean in dB; equivalently the linear-power factor is lognormal. Negative SF
draws are legitimate relative enhancement, not an arithmetic sign error.

Independent 600-km-altitude checks using equation 6.6-3:

| Elevation | Slant range (m) | FSPL at 2 GHz (dB) |
|---|---:|---:|
| 90 | 600000.000 | 154.033625 |
| 30 | 1075088.017 | 159.099480 |
| 10 | 1931635.359 | 164.189103 |

The owning model's horizon/elevation/range rejection prevents physically
unusable visible-link calls in the usual configuration. Public low-level
helpers do not themselves enforce all physical domains: frequency/range must
be positive; distances should be consistent; height should describe a valid
platform above the terminal. A direct FSPL call with zero range is not
validated. `geometryFromDistances()` takes the positive height magnitude
from `sqrt(max(0,d3D²-d2D²))` and cannot recover the sign of endpoint altitude.
The actual NTN runtime avoids that ambiguity by passing signed endpoint
height difference directly to `computeGeometry()`.

### 6.2 Complete SF/clutter table comparison

All **162 entries** match tables 6.6.2-1 to 6.6.2-3. Each row lists
`sigma_LOS`, `sigma_NLOS`, and **NLOS** clutter loss, all in dB.
LOS clutter is correctly **zero**, not the CL column below.

Dense urban, table 6.6.2-1:

| Elevation | S sigma LOS | S sigma NLOS | S CL | Ka sigma LOS | Ka sigma NLOS | Ka CL |
|---|---:|---:|---:|---:|---:|---:|
| 10 | 3.5 | 15.5 | 34.3 | 2.9 | 17.1 | 44.3 |
| 20 | 3.4 | 13.9 | 30.9 | 2.4 | 17.1 | 39.9 |
| 30 | 2.9 | 12.4 | 29.0 | 2.7 | 15.6 | 37.5 |
| 40 | 3.0 | 11.7 | 27.7 | 2.4 | 14.6 | 35.8 |
| 50 | 3.1 | 10.6 | 26.8 | 2.4 | 14.2 | 34.6 |
| 60 | 2.7 | 10.5 | 26.2 | 2.7 | 12.6 | 33.8 |
| 70 | 2.5 | 10.1 | 25.8 | 2.6 | 12.1 | 33.3 |
| 80 | 2.3 | 9.2 | 25.5 | 2.8 | 12.3 | 33.0 |
| 90 | 1.2 | 9.2 | 25.5 | 0.6 | 12.3 | 32.9 |

Urban, table 6.6.2-2:

| Elevation | S sigma LOS | S sigma NLOS | S CL | Ka sigma LOS | Ka sigma NLOS | Ka CL |
|---|---:|---:|---:|---:|---:|---:|
| 10 | 4 | 6 | 34.3 | 4 | 6 | 44.3 |
| 20 | 4 | 6 | 30.9 | 4 | 6 | 39.9 |
| 30 | 4 | 6 | 29.0 | 4 | 6 | 37.5 |
| 40 | 4 | 6 | 27.7 | 4 | 6 | 35.8 |
| 50 | 4 | 6 | 26.8 | 4 | 6 | 34.6 |
| 60 | 4 | 6 | 26.2 | 4 | 6 | 33.8 |
| 70 | 4 | 6 | 25.8 | 4 | 6 | 33.3 |
| 80 | 4 | 6 | 25.5 | 4 | 6 | 33.0 |
| 90 | 4 | 6 | 25.5 | 4 | 6 | 32.9 |

Suburban and rural, table 6.6.2-3:

| Elevation | S sigma LOS | S sigma NLOS | S CL | Ka sigma LOS | Ka sigma NLOS | Ka CL |
|---|---:|---:|---:|---:|---:|---:|
| 10 | 1.79 | 8.93 | 19.52 | 1.9 | 10.7 | 29.5 |
| 20 | 1.14 | 9.08 | 18.17 | 1.6 | 10.0 | 24.6 |
| 30 | 1.14 | 8.78 | 18.42 | 1.9 | 11.2 | 21.9 |
| 40 | 0.92 | 10.25 | 18.28 | 2.3 | 11.6 | 20.0 |
| 50 | 1.42 | 10.56 | 18.63 | 2.7 | 11.8 | 18.7 |
| 60 | 1.56 | 10.74 | 17.68 | 3.1 | 10.8 | 17.8 |
| 70 | 0.85 | 10.17 | 16.50 | 3.0 | 10.8 | 17.2 |
| 80 | 0.72 | 11.52 | 16.30 | 3.6 | 10.8 | 16.9 |
| 90 | 0.72 | 11.52 | 16.30 | 0.4 | 10.8 | 16.8 |

The revision matters, particularly for corrected rural shadow parameters.
Do not substitute an earlier 38.811 table while keeping the v15.4.0 claim.

### 6.3 Shadowing marginal and temporal correlation

`shadowingStdDev()` picks the correct LOS/NLOS sigma, band and environment.
`computeNtnShadowingDeviate()` stores a standard normal `z`, then attenuation
adds `sigma(alpha,LOS)*z`. A standardized deviate is the right representation
when sigma changes with elevation: the current marginal remains zero-mean
normal with the requested variance. Shadowing is skipped when disabled and
for background UEs; the latter are excluded from this study.

The time evolution is not the full NTN correlation model. It freezes `z`
until `elapsedTime * currentUeSpeed > correlationDistance`, then updates

```text
a = exp(-0.5 * distance / correlationDistance)
z_new = a*z_old + sqrt(1-a²)*normal(0,1)
```

That preserves the Gaussian marginal under its assumptions, but is inherited
Simu5G behavior. It does not track actual accumulated path length under
arbitrary acceleration, the changing scattering geometry of a moving
satellite, or the cross-correlations of all NTN large-scale parameters.
Default correlation distance is 50 m. Section-6.7.2 tables distinguish 37 m
LOS, 50 m for most NLOS cases and 120 m rural NLOS, with additional correlated
channel parameters. Those are not selected here. A stationary UE's deviate
can remain frozen throughout a satellite pass; only sigma/LOS changes.

This is a custom time-series limitation, rather than a failure of the
section-6.6 snapshot SF formula. It should be calibrated explicitly before
claiming realistic blockage durations, shadowing correlation or time-domain
outage distributions.

## 7. Sections 6.6.3-6.6.5 penetration and atmosphere

### 7.1 Building penetration, section 6.6.3

The report supplies an ITU-R P.2109-based building-entry model with different
traditional/thermally-efficient coefficients, probability-dependent combined
lognormal loss and elevation correction (equations 6.6-5 to 6.6-7).
None of that NTN-specific model is implemented.

For outdoor satellite deployments D1-D4, table 6.10.1-1 says no O2I loss:
omission is appropriate. It becomes a missing feature for indoor HAPS, where
the report permits indoor operation. Inherited terrestrial building loss
does not automatically fill this gap on the NTN route. A future indoor HAPS
implementation needs the appropriate model and tests, not just a Boolean
change to `insideBuilding`.

### 7.2 Gaseous absorption, section 6.6.4

The source says loss depends on frequency, elevation, altitude and water
vapour density. Below 10 GHz it may normally be neglected; below 10-degree
elevation calculation is nevertheless recommended above 1 GHz.

Its system-level baseline uses the approximate ITU-R P.676 Annex-2 method,
except at UE altitude above 10 km or within 0.5 GHz of resonance-line centres.
Annex 1 provides the complete method. All baseline UEs use geometric height
0 km and the ITU-R P.835 mean annual global reference atmosphere:

| Quantity | Reference value |
|---|---:|
| Temperature T | 288.15 K |
| Dry-air pressure p | 1013.25 hPa |
| Water-vapour density rho | 7.5 g/m³ |
| Water-vapour partial pressure e = rho*T/216.5 | 9.98 hPa |

Figure 6 of P.676 supplies the corresponding frequency-dependent zenith
attenuation. Equation 6.6-8 then scales it:

```text
PL_A(alpha,f) = A_zenith(f) / sin(alpha)
```

Current `atmosphericLoss()` correctly applies this elevation law and rejects
nonpositive elevation when the term is enabled. NTN initialization rejects
negative zenith attenuation. However, there is **no P.676 frequency-to-zenith
calculation**, no atmosphere-parameter model and no table of zenith values.
The user supplies the scalar for each channel/carrier.

The default `zenithAtmosphericAttenuation=0dB` disables absorption. Startup
warns when Ka tables are selected, but that warning does not supply the
mandatory component. Table 6.10.1-1 classifies absorption mandatory for D1/D4
(around 20-GHz DL/30-GHz UL) and negligible for S-band D2/D3 and D5 HAPS.
Thus the default is acceptable for the supplied 2-GHz baseline but incomplete
for Ka satellite operation unless an appropriate value is configured.

For an illustrative supplied zenith value of 0.26 dB, loss is 0.26 dB at
90 degrees, 0.52 dB at 30 degrees and 1.4973 dB at 10 degrees. Omitting it
overstates received power by that amount. The report does **not** prescribe
0.26 dB as a universal Ka constant; the frequency and atmosphere determine it.
The approximate 20/30-GHz values in implementation comments should not be
mistaken for automatically evaluated or fully independently calibrated inputs.

The Ka warning also depends on selected table band, not a separate physical
frequency/deployment validator. Explicitly forcing S tables at a high
frequency can suppress that warning without satisfying the source's physics.

### 7.3 Rain and clouds, section 6.6.5

Clear sky is explicitly the system-level baseline. Rain/cloud attenuation is
negligible below 6 GHz; location-specific weather/CDF alternatives are
described for studies that need them. Table 6.10.1-1 note 3 also permits these
losses to be accounted for in system dimensioning rather than simulated
again; it points to P.618 rain and P.840 cloud models when required.

The current omission is therefore **not a mandatory baseline bug**. It limits
rain availability/fade-margin/weather studies. Clear sky does not eliminate
gaseous absorption, so it cannot justify a zero Ka gas term. Any future weather
loss should state whether it is already included in a link budget to avoid
double counting.

## 8. Every scintillation subsection in section 6.6.6

### 8.1 Overview and indices, 6.6.6.1 and 6.6.6.1.1

The report describes ionospheric amplitude/phase fluctuations and indices such
as S4, with dependence on location, time, solar activity and disturbance
regime. The implementation does not generate those indices, random physical
processes, phase fluctuations or interfrequency event correlation. It chooses
the fixed system-level loss baseline. That is a legitimate scope choice for
the stated margin calculation; it is not a full ionosphere simulator.

### 8.2 Location dependence, 6.6.6.1.2

The fixed ionospheric margin is enabled by
`equatorialIonosphericScintillation`, false by default. This represents the
approximately +/-20-degree equatorial region. It is an input, not a computed
geomagnetic latitude. Outside that region the code uses zero below-6-GHz
amplitude loss, consistent with the report's baseline treatment, including
its stated high-latitude amplitude simplification. It does not model the
remaining high-latitude phase phenomena.

There is a separate height gate: platform height must be at least 100 km to
cross the modeled ionosphere. It correctly keeps 8-50-km airborne platforms
out of the satellite ionospheric margin. The exact 100-km threshold is a
declared implementation separation convention, not a quantitatively derived
ionospheric-layer model in the report.

### 8.3 Frequency scaling, 6.6.6.1.3

The code uses the frequency factor in the section-6.6.6.1.4 baseline procedure:
`P_fluc(f)=P_fluc(4GHz)*(f/4GHz)^(-1.5)`. It does not implement all the
underlying index/frequency-correlation relationships as separate stochastic
models. Do not conflate correct scaling of a fixed loss with a general
multifrequency scintillation realization.

### 8.4 Ionospheric loss, 6.6.6.1.4

For enabled equatorial spaceborne links below 6 GHz, the implemented formula
is

```text
PL_s = 1.1 * (fc_GHz/4)^(-1.5) / sqrt(2) dB
```

It uses the 99% P3 reference procedure and equation 6.6-13 conversion
`A_IS=P_fluc/sqrt(2)`. At 2 GHz this gives exactly 2.2 dB. Disabled
scintillation, non-equatorial cases or airborne height below the gate give
zero ionospheric loss. This follows the fixed baseline; the underlying
P3 graph was not re-digitized independently in this audit.

### 8.5 Troposphere and baseline, 6.6.6.2 and 6.6.6.2.1

Above 6 GHz the source explicitly suggests a 99% attenuation reference at
20 GHz in Toulouse as the system-level baseline, or an optional UE-specific
draw from the corresponding CDF. All nine implemented table values match:

| Elevation (degrees) | Baseline attenuation (dB) |
|---|---:|
| 10 | 1.08 |
| 20 | 0.48 |
| 30 | 0.30 |
| 40 | 0.22 |
| 50 | 0.17 |
| 60 | 0.13 |
| 70 | 0.12 |
| 80 | 0.12 |
| 90 | 0.12 |

Using this reference table above 6 GHz is the stated baseline; absence of a
general climate/frequency simulator is not a missing mandatory baseline
calculation. The optional CDF/statistical alternative is absent.

The implementation reuses nearest-row lookup by default and optional linear
interpolation. Unlike the LOS/SF/CL subsections, the tropospheric subsection
does not separately prescribe a between-row lookup rule; nearest lookup here
should be called a declared convention rather than an explicitly mandated
interpolation algorithm.

At exactly 6 GHz neither the `<6` ionospheric nor `>6` tropospheric branch
applies. This reflects a literal boundary convention and is uncalibrated as a
physical transition. It has no effect on the supplied 2-GHz examples.

## 9. Antennas, beams, polarization and Faraday rotation

### 9.1 Platform pattern, section 6.4.1

The report specifies a normalized circular-aperture reflector Bessel pattern
for satellites. Antenna aperture and off-boresight angle determine the beam
and sidelobes. HAPS may use that pattern or the referenced 3GPP panel-array
pattern with dual linear polarization.

Current `computeAngularAttenuation()` returns zero. The NTN model substitutes
constant gain through

```text
gainDifference = (G_sat + G_ue_sat) - (G_enb + G_ue)
returnedAttenuation = propagationPlusShadowing - gainDifference
```

Adding the shared terrestrial gain sum then yields the correct NTN constant
sum when endpoint/channel parameters are consistent. It does not double count
satellite and terrestrial gains. This bookkeeping is correct.

It does not implement aperture, boresight, steering/tracking, sidelobes,
off-axis gain, beam layout or a moving/steered footprint. `OMNI` is required
to avoid the terrestrial sector pattern; it is not the report's antenna model.
The same check also excludes the optional HAPS panel pattern when HAPS are
classified as NTN. Coverage thresholds are geometric filters, not beam gain.

### 9.2 UE patterns, section 6.4.2

The source's quasi-isotropic linearly polarized dipole, co-phased dual-linear
array, and VSAT circularly polarized antenna options are absent. A constant
`antennaGainUeSatellite` does not implement the dipole's orientation response,
an array factor, pointing or polarization mismatch. Consequently, directional
and polarization-sensitive link-budget/beam-edge conclusions are outside the
current model's evidence.

### 9.3 Faraday rotation, section 6.8.2

No Faraday rotation or polarization matrix exists in this scalar power model.
It cannot produce time/frequency-dependent polarization rotation or its loss
for a selected linear/circular receiver. This is a declared omitted physical
feature; it is separate from the fixed amplitude scintillation margin and
does not imply that such a margin was numerically miscalculated.

## 10. Methodology, fast fading and Doppler beyond the scalar formula

### 10.1 System/link methodology, sections 6.5.1-6.5.2

Section 6.5.1 describes drop-based simulations and channel-coefficient
generation using the referenced terrestrial GSCM process with NTN parameters.
Its simplified alternative is permitted when all UE links meet flat-fading
conditions. Section 6.5.2 identifies dedicated CDL/TDL link models for
frequency-selective work.

The code implements useful large-scale marginals and custom temporal
evolution, not that complete coefficient pipeline. Saying that section 6.6
is implemented does not justify saying the report's complete system-level
channel is implemented. Continuous handover simulations are custom
extensions beyond the source's drop methodology and need their own
time-domain validation.

### 10.2 Model selection and flat-fading eligibility, section 6.7

The report's fast-fading default is based on TR 38.901 with NTN parameters.
It permits the simplified ITU two-state alternative under stated conditions.
Its documented sufficient S-band conditions include minimum elevation at
least 20 degrees, approximately 5-dB maximum fading margin/quasi-LOS,
bandwidth at most 5 MHz, and rural/suburban/urban environment. In general
bandwidth must be below the coherence bandwidth determined from delay spread.
Directional/open conditions can make flat fading easier, but the criterion
still matters.

The code does not calculate the 95th-percentile delay-spread coherence
bandwidth, test those eligibility conditions or select a corresponding NTN
model. Its default minimum elevation is 10 degrees. Merely using a small
number of bands or a single scalar per band does not prove compliance with
either source alternative.

### 10.3 ITU flat fading, section 6.7.1

The source's two-state LMS model includes GOOD/BAD conditions, semi-Markov
state durations, direct-path lognormal fluctuations and diffuse multipath
(Loo distribution), and a Rice tap/K-factor for the short-drop version.
Longer simulations require evolving the direct-path statistics rather than
keeping one K-factor indefinitely. Its state probabilities are not obtained
by simply applying the section-6.6.1 LOS table.

None of these state/duration/distribution components is implemented. The
current local `ntnLos` Boolean is not the ITU GOOD/BAD process. Generic
Rayleigh/Jakes multipath contains no explicit LOS Rice component, even if
`ntnLos="los"` makes clutter loss zero. LOS only changes large-scale CL/sigma
in the current implementation.

A future ITU two-state implementation must respect equation 6.7-1: that model
already includes clutter/shadow effects. Adding it on top of the existing
independent SF/CL without adjusting the basic loss would double count those
components. This is an important design constraint for improvement.

### 10.4 Frequency-selective model, section 6.7.2

The report replaces TR 38.901's parameter tables with NTN scenario, band,
elevation and LOS/NLOS tables. These include delay spread, departure/arrival
angular spreads, K-factor, cluster counts, ray parameters, XPR,
cross-correlations and correlation distances. Tables 6.7.2-1aa/-1ab supply
angular scaling factors for smaller cluster counts.

None of those detailed NTN tables drives current Jakes generation. The
shared model defaults to six equal-power paths, random arrival-angle factors
and exponential delays from one `delayRms=363ns`. It does not generate
scenario/elevation-dependent NTN clusters or a polarization-aware complex
channel matrix. Per-band realizations are drawn independently; this is not
the report's calibrated frequency correlation/delay profile.

The large-scale `ntnScenario`, LOS and elevation do not change the inherited
delay spread or path distribution. This is a significant full-channel scope
gap, not a bad transcription of the implemented section-6.6 tables.

### 10.5 Requested paper Doppler versus report Doppler

The requested paper uses

```text
v_rad = abs((v_sat - v_UE) dot r_hat)
f_D   = v_rad * fc / c
```

The implementation correctly uses relative velocity, direction normalization,
absolute speed magnitude, carrier in Hz and division by the speed of light.
The sign is intentionally discarded because this is a speed driving Jakes;
it is not a signed carrier-frequency-offset model. Corrected spherical mode
evaluates the mapped geometry; flat modes use the documented paper/legacy
Cartesian convention. `satelliteDoppler=false` restores the UE-speed input.
Terrestrial gating preserves base behavior.

TR 38.811 section 6.7.1 treats Jakes as the UE-mobility spectrum plus an
additional satellite-motion shift; section 6.9.2 explicitly applies that
additional shift to all taps. Current Jakes instead multiplies the supplied
satellite radial Doppler by each random arrival-angle factor. It therefore
changes multipath spread/time selectivity, rather than simply giving all paths
the same satellite shift. This is an **intentional paper-based extension**,
not an error in transcription of the paper. It is nevertheless different
from the complete report treatment.

Disabling `satelliteDoppler` restores the original UE-speed-based Jakes input
without adding a common satellite carrier shift. Adding a
common phase alone also does not create power loss: its magnitude is one.
Receiver tracking, residual CFO and ICI need an explicit impairment/receiver
model if those performance effects are to be studied. The paper explicitly
does not claim those effects, so their absence is not a paper-formula bug.

### 10.6 Time-varying phase, section 6.8.1

The instantaneous spherical radial speed is now consistent. The inherited
Jakes phase calculation still uses

```text
phi_i(t) = 2*pi*(a_i*f_D(t)*(t-0.001) - delay_i*fc)
```

For a varying frequency, the Doppler phase should accumulate its history.
Differentiating the current expression gives the effective frequency

```text
a_i * (f_D(t) + (t-0.001)*f_D'(t))
```

rather than `a_i*f_D(t)`. Thus a changing radial speed changes the implied
past phase. Discrete velocity/geometry updates can introduce phase jumps;
even a smooth frequency curve has the wrong instantaneous phase derivative.
The source's time-varying Doppler/phase model is not implemented by updating
only the speed multiplier. This is inherited from the shared fading method
and compatible with the paper's reuse of that method, but limits physically
accurate fading time correlation over a satellite pass.

The constant `t-0.001` also embeds a 1-ms convention rather than a complete
numerology-aware phase-history model. A fixed frequency's time origin is
largely a phase convention; the missing accumulation under changing frequency
is the material issue here.

### 10.7 CDL/TDL, sections 6.9, 6.9.1 and 6.9.2

NTN-CDL-A/B describe NLOS profiles and C/D include LOS/specular components.
Their normalized delays, powers, angles, per-cluster spreads and XPR are not
loaded. NTN-TDL-A/B similarly provide NLOS taps; C/D include a Rice LOS tap
(the reference notes K1 values 10.224 and 11.707 dB). TDL delay scaling,
desired-K-factor scaling and the common satellite shift on all taps are absent.

The profile tables cannot be called incorrectly transcribed: they are not
implemented at all. Generic fixed-RMS exponential Jakes delays and a BLER
lookup are different abstractions. Dedicated link-level or standardized
frequency-selective validation needs these models or a clearly justified
alternative scope.

## 11. Runtime consistency and reproduced defects

### 11.1 Independent downlink LOS realizations: active defect

For actual DL reception, `StochasticChannelModel::linkFor()` runs on the UE
instance. For DL CQI computed at the platform, it sets `useUeSideMaps=true`.
Jakes then uses the UE's fading map, and `computeNtnShadowingDeviate()` uses
the UE's normalized shadow deviate. However, `getNtnAttenuation()` still reads
and writes **the current instance's local `losMap_`** regardless of that flag.
The CQI calculation and receiver therefore draw independent LOS/NLOS for the
same downlink, with different CL and potentially different sigma.

This is inherited architectural behavior but is active with the NTN default
`ntnLos="dynamic"`. It affects ordinary UEs, not just background traffic.
With probability p, independent states disagree with probability
`2*p*(1-p)`; Urban at 30 degrees, p=0.493, is nearly a 50% disagreement rate
for independent first draws. Temporal behavior adds persistence rather than
making the two realizations one channel.

Reproduction using a temporary INI file. Replace the include path with the
absolute path of this checkout; it must precede the configuration so that
`SatelliteLink` is defined:

```ini
include /absolute/path/to/Simu5G/simulations/ntn/omnetpp.ini

[Config DynamicLosAudit]
extends = SatelliteLink
sim-time-limit = 0.08s
*.ue[0].mobility.initialX = 1500km
**.mobility.constraintAreaMaxX = 2000km
**.ntnLos = "dynamic"
**.ntnScenario = "Urban"
**.shadowing = false
**.fading = false
**.eNodeBTxPower = 76dBm
```

With matching debug builds and project environments sourced, run from the
original example directory so the relative `./demo.xml` lookup resolves:

```sh
cd "$SIMU5G_ROOT/simulations/ntn"
simu5g_dbg -u Cmdenv -f /absolute/path/to/audit.ini -c DynamicLosAudit -r 0 \
  --seed-set=4 --cmdenv-express-mode=false \
  --result-dir=/absolute/path/to/audit-results
```

The increased power only ensures that data reaches the receiver; it is a
diagnostic setup, not a proposed study configuration. Run with seed-set 4 and
verbose Cmdenv output. Both endpoints are stationary at the same positions:
satellite `(0,0,600000)m`, UE `(1500000,0,0)m`. The canonical link key printed
is `[1,2049]`, elevation 14.0742 degrees, range about 1,676,470 m.

| Evaluation | Time | LOS | FSPL+CL+PLg+PLs | Returned attenuation |
|---|---:|---|---:|---:|
| UE data reception | 0.012 s | NLOS | 197.259 dB | 185.259 dB |
| Satellite DL CQI | 0.014 s | LOS | 162.959 dB | 150.959 dB |

The **34.3-dB difference** is exactly the nearest-10-degree Urban S-band
clutter loss. There is no movement, SF or fast fading to explain it. This
can cause grossly inconsistent CQI/AMC/outage predictions. Fixed `ntnLos`
avoids the particular defect, but a fixed state is not a general fix for a
study that intentionally needs dynamic blockage.

Improvement: give each downlink one canonical LOS realization, including
redraw history, and make CQI and reception consult it consistently with the
already shared fading/shadow representation. Add a regression using dynamic
LOS with fading/SF disabled and compare same-link CQI/reception loss before
and after mobility-triggered redraws.

### 11.2 Heterogeneous endpoint gains: configuration limitation

The gain-correction algebra is correct under the declared assumption that
models on a carrier use consistent gain parameters. Peer checks only verify
type/carrier and reject the terrestrial anisotropic platform pattern; they do
not verify gains, scenario, threshold, LOS mode or atmospheric settings.

Diagnostic reproduction: start with deterministic `SatelliteLink` and change
only the satellite channel model's `antennaGainSatellite` from 30 to 40 dBi.
The UE retains 30 dBi. The model accepts this configuration, but platform DL
CQI predicts **27.4611 dB**, while actual UE reception remains **17.4611 dB**.
Each side applies its own local gain correction. This is not a defect in a
valid homogeneous setup; it demonstrates that per-platform antenna gains
cannot currently be configured independently by editing just one peer.

Ordinary interference budgets can similarly combine an interferer's local
attenuation correction with the evaluating model's gain sum. Document matching
carrier parameters now; later either validate equality or obtain physical
transmit/receive gains from the appropriate endpoints. Add a heterogeneous
gain test before claiming independent satellite-beam/link-budget support.

### 11.3 LOS/shadow ownership, reciprocity and state lifetime

Pair keys correctly distinguish different UE-platform links. The shared DL
Jakes and normalized SF map avoids a separate random fading/deviate merely
because the platform computes CQI. The missing LOS sharing above is the
exception. UL and DL can retain separate channel realizations, which can be a
valid abstraction for FDD; that should not be confused with inconsistent
evaluations of the *same* downlink.

No full statistically validated multisatellite spatial consistency or
correlation between links is provided. Returning to an existing pair can
reuse its stored state; there is no ephemeris/blockage-driven state model.
This is a design limitation to evaluate for long-duration/multisatellite
studies, not a demonstrated collision between ordinary pair keys.

### 11.4 Initial cell selection and radio range

Initial association in `PhyUe::findCandidateEnb()` directly scans Binder gNBs,
filters RAT/carrier eligibility and calls `getRSRP()`. It does not depend on a
received channel-control beacon. The synthetic initial control info leaves
the destination UE ID unset, so initial NTN state/velocity lookup uses
`NODEID_NONE`: it can omit a moving UE's Doppler contribution and use a
separate initial realization. Later addressed beacons/reception use the
registered UE ID. This is a lower-priority inherited initial-measurement
limitation, distinct from the excluded background UE issue.

Actual received beacons and ongoing handover measurements still use
channel-control neighbor range. The example extends it through pMax/sat/alpha.
Those settings control geometric delivery, not the physical satellite
transmit power or NTN attenuation. Successful initial association alone does
not validate beacon coverage. Claims that a short channel-control range
necessarily prevents the initial direct scan from finding a satellite are
incorrect and have been avoided in the new guide.

### 11.5 Classification, peer checks and coverage

Absolute base-station `z > 100km` is the default classification heuristic.
Exactly 100 km is terrestrial; the threshold is not compared with UE-relative
height or a satellite type. To classify HAPS as NTN the threshold must be
lowered. Terrain/elevated coordinate origins and aircraft UEs need care.

NTN peer checks are useful: wrong model type on an ordinary peer or an NTN
platform using the terrestrial sector pattern is rejected. Numeric mismatch
is not validated. `resolveBaseStationId()` uses the known cell ID where
available and otherwise a nearest-platform-position search. It does not
require an exact coordinate match or resolve every co-located-platform
ambiguity, so identity-aware calls are preferable for advanced constellations.

Minimum elevation and optional maximum slant range are applied before loss
terms. The default 10 degrees agrees with the first table row and ordinary
study minimum. The finite 999-dB sentinel effectively removes normal-power
links; it is not a physical propagation-loss law or an explicit antenna beam
mask. Optional terrestrial distance cutoff is a study control, not a newly
derived 38.901 limit. Neither distance cutoff is active by default.

## 12. Propagation delay and network-level realism

The missing radio delay is confirmed on the actual paths:

| Path | Evidence | Current propagation delay |
|---|---|---:|
| User/control unicast | `PhyBase::transmitFrame()` calls `sendUnicast()`; `PhyBase.cc:214` uses `sendDirect(frame,0,duration,...)`. | 0 |
| UE feedback | `PhyUe` uses the same unicast delivery path. | 0 |
| gNB beacons/broadcast | `sendBroadcast()` -> `ChannelAccess` -> `LteChannelControl.cc:80-81`, `delay=0.0`. | 0 |

The supplied networks instantiate `LteChannelControl`. A generic
`ChannelControl` elsewhere computes distance/c, but that does not supply delay
to these active paths. The `NtnChannelModel` distance is currently used for
power calculations, not flight time.

At 600 km overhead, a regenerative service link alone needs about **2.0 ms
one way**. At 10-degree elevation the implemented spherical range implies
about **6.44 ms** one way. GEO overhead needs about **119.4 ms**. A bent-pipe
architecture also needs the feeder link and its gateway geometry; the ordinary
gNB-at-altitude example has no separate feeder-link implementation.

Omitting radio flight time affects packet delay, feedback freshness, HARQ/RLC
timing, TCP feedback and handover signaling interpretations. Existing core/X2
delays are not automatically the missing satellite service-link delay.
Adding realistic delay is not merely changing one path-loss formula: direct
unicast, beacons, feedback, endpoint motion during flight and affected timers
must be assessed together. This is a priority if latency or transport behavior
is a research outcome; it may be deliberately excluded in a power-only study.

Chapter 7 discusses NTN effects on timing, access, synchronization, HARQ,
mobility and protocol loops. The current channel extension does not by itself
implement all those adaptations, nor does this audit claim that every existing
Simu5G protocol timer is NTN-ready.

## 13. Interference and excluded background paths

Ordinary multicell DL/UL interference routes through the polymorphic
`getAttenuation()` interface, so NTN classification, geometry, gain correction
and coverage can apply. This is an important correct integration point. The
two-cell demonstration exercises ordinary downlink coexistence on one carrier.

The interference paths generally use large-scale attenuation and occupancy,
not a separate fast-fading/Jakes realization for every interfering link.
Thus a satellite's Doppler flag affects desired-signal fading evaluation; it
does not create a corresponding Doppler-varying interference waveform. This
is inherited Simu5G abstraction and falls short of a full per-link coefficient
model. The gain-consistency assumption in section 11.2 also applies.

The user explicitly excludes **BackgroundUe** from the current study. The
following are retained as scope notes, not requests to broaden this task:

- Moving background UEs have configurable mobility but their velocity is
  filtered out of NTN mobility collection and their synthetic IDs do not
  retrieve an ordinary Binder velocity. Their UE Doppler contribution is
  lost. Stationary background UEs do not expose that omission.
- If optional **background cells** are enabled, their uplink interference into
  a satellite uses inherited `computeExtCellPathLoss()` and terrestrial
  TR 36.814, not NTN loss/gains. At satellite distances this may throw a
  terrestrial validity error or suppress the interference through the
  tolerated-distance sentinel. Background cells are a separate feature from
  using ordinary UEs for background application traffic. Neither supplied NTN
  demonstration contains them.
- Inherited `getSIR()` bypasses the Doppler hook and
  `getReceivedPower_bgUe()` directly uses terrestrial formulas. No active
  repository callers were established for those exposed helper paths beyond
  their wrappers; do not present them as defects demonstrated by these demos.

## 14. Parameter and API validation assessment

The [guide](ntn-channel-model.md) lists every added NED parameter and default.
Current checks reject unknown scenario/band/geometry/LOS strings, a nonpositive
classification threshold, minimum elevation outside (0,90], nonpositive LOS
elevation decorrelation and negative zenith attenuation. Those are useful
checks, especially before dividing gas loss by sine of elevation.

Remaining input/model assumptions:

| Area | Current behavior | Improvement if the domain is needed |
|---|---|---|
| Frequency/table mismatch | Arbitrary S/Ka override and 6-GHz auto convention accepted. | Validate intended deployment and report extrapolation explicitly. |
| Global coordinate span | No principal-arc or ECEF-input guard. | Reject invalid local-map span or use an actual global transform. |
| Terminal altitude | Sphere-at-terminal abstraction using height difference. | Explicit endpoint radii for aircraft/high-altitude UE work. |
| Low-level range/frequency | Public helpers assume valid positive quantities. | Define/enforce contracts and test unsupported boundaries. |
| Endpoint numerical settings | Type checks do not compare threshold, scenario, LOS, gains or gas parameters. | Validate agreement or obtain parameters from canonical physical endpoints. |
| HAPS | Threshold can select NTN, but indoor/panel/full D5 details absent. | Add a supported deployment profile before claiming complete HAPS support. |
| Open/AWGN | Manual fixed-LOS/no-fading/no-shadow setup. | Provide a named, tested preset if needed. |
| Mobility | Cached reported vectors and final-init refresh. | Validate update intervals for accelerated/curved motion; no additional constant-linear velocity bug was found. |
| Pair identity fallback | Nearest registered platform at coordinate. | Use explicit identity or validate match/tie cases for advanced constellations. |

`Tr38811PathLossModel` is created by `NtnChannelModel`; setting the terrestrial
`pathLossType` string to `Tr38811` is not the supported selection mechanism.
The base strategy remains terrestrial so mixed links can delegate correctly.
Likewise `dynamicLos`, `fixedLos`, terrestrial heights and building parameters
must not be mistaken for controls of satellite `ntnLos` or its coordinate
height. Components use carrier frequency from the actual channel instance.

## 15. Current verification evidence and gaps

Fresh validation on 2026-10-25 used the existing debug library, verified to be
newer than the current production C++ sources, and freshly generated/compiled
unit tests from the current test/reference files. The preceding authorized
Doppler implementation turn had rebuilt the affected production sources.
No production changes were made during this documentation audit.

| Check | Result | What it establishes |
|---|---|---|
| Word-table vs C++ comparison | 198 values, zero mismatches | Exact LOS/SF/CL/troposphere transcription for this revision. |
| `Tr38811PathLoss` | 2516 graded cases and 3 model checks passed | Deterministic formulas, tables, geometry, gates and selected boundaries. |
| `NtnDopplerSpeed` | 67 graded cases and 58 model checks passed | Flat equation-13 arithmetic, current runtime geometry policy, and signed derivatives of all three range functions. |
| `SatelliteLink` run 0 | Full fingerprint passed; DL SINR 17.461098346777987 dB | Current deterministic end-to-end configured budget. |
| `LeoPass` run 0 | 20 s, 193133 events; full current fingerprint passed | One ordinary UE, one terrestrial gNB and one moving satellite run successfully. |
| UMa original/NTN terrestrial pair | Identical 127075 events and all computed fingerprint components | No observed terrestrial behavior difference for this control. |
| RMa original/NTN terrestrial pair | Identical 127398 events and all computed fingerprint components | Same for this rural control. |
| Dynamic LOS diagnostic | Reproduced 34.3-dB same-link CQI/reception discrepancy | Active ordinary-UE consistency defect. |
| Heterogeneous gain diagnostic | Reproduced 10-dB DL CQI/reception discrepancy when one peer alone changes gain | Declared homogeneous-gain assumption is not enforced. |

Current moving-pass fingerprint is
`012b-0d57/tplx;9bbd-8aad/tilx;5e21-7397/~tNl;575b-4efa/sz`.
Terrestrial controls match their NTN counterparts exactly, but the stored
statistics (`sz`) component differs equally for each original/NTN pair in
this environment, as it did in the earlier audit. The first three stored
components match. Therefore **do not report that every stored terrestrial
fingerprint passed**, or change those baselines without investigating the
environment/statistic difference.

Artifacts from the current audit are under
`/private/tmp/ntn-current-audit-in9u7lcw/`, including command JSON, unit outputs,
smoke results and the two diagnostics. Temporary paths are evidence for this
run, not a permanent distributed test suite. The dynamic-LOS override above
and repository tests make the important experiments reproducible.

The unit-test strength is numerical coverage, including independent geometric
range calculations and finite differences rather than copying the production
range derivative into the reference. The reference grader rejects nonfinite
actual/expected values. A passing math test is not a test of canonical channel
state ownership, mobility subscription wiring or the full physical model.

The demonstrations both use one ordinary UE, one 2-GHz carrier and DL CBR
traffic. Enabling an uplink-interference flag in a configuration does not
establish substantial UL/multi-UE coverage. Important untested or insufficiently
tested areas include:

- Canonical dynamic-LOS sharing across feedback, reception and redraws.
- Statistical SF mean/variance, correlation and outage/state-duration behavior.
- Jakes time correlation under varying Doppler, and numerology dependence.
- Multiple satellites/cells/carriers, distinct endpoint parameters and identity
  fallback, co-located platforms and handover state reuse.
- Ordinary UE UL data and dedicated simultaneous UL interferers.
- Ka end-to-end budget with a traceable P.676 input and asymmetric UL/DL
  frequencies.
- Equatorial S-band end-to-end margin and explicit scintillation setting.
- Coverage boundary transitions, below-horizon/global-map rejection and
  unsupported input/peer configuration errors.
- Acceleration/curved mobility, initial candidate UE velocity and long passes.
- Bessel beams, polarization, LMS/GSCM distributions, CDL/TDL and propagation
  delay, which cannot be validated before those features exist.

## 16. Improvement priorities and acceptance criteria

Priorities below distinguish the current outdoor S-band/full-UE study from
optional expansion. They are recommendations, not claims that changes were
made or requirements to implement every feature for every study.

| Priority | Improvement | Why it matters | Acceptance evidence |
|---|---|---|---|
| 1: active consistency | Share one DL LOS realization between CQI and receiver. | Current dynamic mode can differ by tens of dB on a stationary link. | Dynamic-LOS same-link CQI/reception loss agrees with SF/fading disabled, including redraw/handover cases. |
| 1: physical latency, if studied | Add correct service-link delay to actual unicast, feedback and broadcast paths; assess timers and feeder architecture. | Current satellite RF delay is zero. | About 2 ms one-way at 600-km zenith, correct elevation-dependent delay and coherent feedback/transport timing. |
| 1: time-domain fading, if studied | Accumulate variable-frequency phase rather than multiplying instantaneous Doppler by absolute time. | Geometry-correct instantaneous speed still gives wrong fading time evolution. | Constant-frequency equivalence, chirp/range-history checks, continuous phase through updates and closest approach. |
| 2: complete NTN fading | Select and implement a justified LMS flat model or NTN GSCM, with direct LOS/Rice component. | Generic Rayleigh/Jakes is not report section 6.7. | Distribution/K-factor/delay/correlation checks against the selected source procedure; no double-counted SF/CL. |
| 2: paper vs standard mode | Separate desired common satellite shift from UE-induced spread when a report-faithful channel is required. | Current option intentionally follows the paper's Jakes extension. | Common shift on all applicable taps, separately justified residual CFO/receiver effects, explicit modeling-mode documentation. |
| 2: heterogeneous links | Enforce consistent endpoint parameters or implement endpoint-aware gains/configuration. | Current one-peer gain changes silently make CQI and reception disagree. | Known gains produce the same physical budget from each evaluator; multisatellite interference budgets verified. |
| 2: Ka before Ka claims | Calculate or require traceable P.676 A_zenith per frequency; validate DL/UL carrier setup. | Mandatory gas absorption is disabled by default. | Known reference atmosphere and elevations reproduce independent gas losses; no arbitrary universal Ka constant. |
| 2: beam/interference studies | Implement platform Bessel and selected UE patterns/pointing, with explicit beams. | Constant gains/cutoffs cannot reproduce beam-edge or sidelobe interference. | Boresight normalization, null/sidelobe/off-axis tests and geometry-aware moving footprint tests. |
| 3: calibrated temporal channel | Define LOS/blockage durations and SF/LSP correlation for the moving-platform study. | Existing time rules are custom and a stationary UE can keep frozen z. | Validated state-duration/correlation/outage statistics, not just marginal table agreement. |
| 3: broader integration | Add multi-UE UL, multisatellite, multicarrier and configuration-error regressions. | Current demonstrations are narrow. | Explicit tests of each claimed supported path and same-link CQI/reception ownership. |
| 3: coordinate robustness | Bound local map domain or add ECEF/orbit/geodetic support as required. | Invalid global separations can wrap; aircraft altitude is approximated. | Principal-arc rejection, horizon tests and independent endpoint/orbit range-rate checks. |
| 3: initialization | Preserve actual UE identity/velocity in initial candidate measurements. | Initial synthetic measurement uses NONE and can differ from addressed measurements. | Moving-UE initial scan agrees with correctly addressed zero-time reference. |
| Optional study expansion | Weather CDFs, Faraday/polarization, indoor HAPS, CDL/TDL link-level details. | Needed only for the corresponding physical/deployment claims. | Source-specific models and tests; preserve clear-sky/outdoor baseline where intentionally chosen. |
| Excluded for current study | Background UE and optional background-cell NTN gaps. | User excludes background UEs; optional background cells also absent in demos. | Reassess only if those features enter the study scope. |

For the present 2-GHz ordinary-UE scenario, canonical DL LOS ownership is the
clearest direct correctness fix. Phase history and physical delay follow in
importance when interpreting time-domain/latency/transport results. Ka gas
absorption becomes necessary before moving the satellite links to Ka; it is
not a missing 2-GHz term of comparable importance in the current baseline.
Do not prioritize clear-sky rain omission or outdoor satellite O2I as if they
were errors in the chosen baseline.

## 17. Documentation changes and snapshot identity

Added/updated in this documentation task:

- [Repository agent guidance](../AGENTS.md): scope, ownership, build/test rules
  and NTN modeling constraints.
- [Model guide](ntn-channel-model.md): configuration, defaults, geometry/speed
  meaning, atmosphere and practical limits.
- [Example README](../simulations/ntn/README.md): running, study purpose,
  deterministic reference and current LEO interpretation.
- [Repository README](../README.md): discoverable NTN guide/audit links and
  bounded feature description.
- This detailed audit, including every channel-model subsection and the
  reproduced ordinary-UE issues.

Production/configuration/test files already modified at the start of this
task were not changed by the audit. The reviewed production SHA-256 values
below identify the current behavior independently of the uncommitted status:

| File | SHA-256 |
|---|---|
| NtnChannelModel.cc | `d5d4e83cc3a952cf72ebbfde812f76c213e3612014d4e017acec81e22f7c3bc2` |
| Tr38811PathLossModel.cc | `5b76f549ae475b321fce1e553fb96087153f41d619f3f4f3e1ec91c6390d3328` |
| NtnChannelModel.ned | `a555dcad969c2323156a82d8e8b96cbaaccaf8d1326c9edd33563116ce9b6ee5` |
| NtnDopplerSpeed.test | `0a151efdefeac3bf42002b9eee4d70086247cd59df16e9c4a8f0216c4fbd3dde` |
| Tr38811PathLoss.test | `f590fd2145b8d4dc6da682c4e4cb04ae4e6c8b91749bfee36c16c99dd35f53b4` |

These are audit provenance, not permanent expected checksums for future
development. Revisit status, tests and documentation whenever an authorized
implementation change alters these behaviors.
