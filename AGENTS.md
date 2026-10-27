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
- The reference is **3GPP TR 38.811 v15.4.0 (2020-09)**. Cite the exact
  section/table/equation. Do not silently substitute another revision, whose
  tables can differ. The local reference supplied during this work was
  `38811-f40.doc`; it contains embedded equations that plain-text extraction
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
- Current dynamic LOS is drawn separately by the DL CQI and reception model
  instances even though they share a fading/shadowing deviate. The audit
  reproduces a 34.3-dB discrepancy. Do not assume that existing pair keys alone
  provide a single downlink realization or describe this issue as fixed.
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
- Satellite gains are constant gains, not a Bessel beam/antenna model.
  Matching endpoint/carrier configuration is important; existing peer checks
  verify model type, not every propagation/gain parameter.
- `zenithAtmosphericAttenuation` is a frequency-dependent input, currently
  zero by default. TR 38.811 requires gas absorption for Ka satellite
  deployments. A warning is not an automatic P.676 calculation. A value such
  as 0.26 dB is not a universal Ka-band constant.
- Clear-sky rain/cloud omission and outdoor satellite terminals are legitimate
  baseline assumptions. Do not present them as mandatory missing fixes.
- The active PHY unicast and `LteChannelControl` broadcast paths use zero radio
  propagation delay. A generic `ChannelControl` distance/c implementation does
  not establish delay support on the actual NTN path.
- Initial cell selection directly scans Binder candidates; received beacons
  and ongoing handover measurements are additionally limited by channel-control
  neighbor range. Do not conflate these paths.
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
