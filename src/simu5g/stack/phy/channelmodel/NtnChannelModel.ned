//
//                  Simu5G
//
// Copyright (C) 2019-2021 Giovanni Nardini, Giovanni Stea, Antonio Virdis et al. (University of Pisa)
// Copyright (C) 2022-2026 Giovanni Nardini, Giovanni Stea et al. (University of Pisa)
//
// This file is part of a software released under the license included in file
// "license.pdf". Please read LICENSE and README files before using it.
// The above files and the present reference are part of the software itself,
// and cannot be removed from it.
//

package simu5g.stack.phy.channelmodel;

//
// Channel model for networks of non-terrestrial (satellite or HAPS) and
// terrestrial base stations.
//
// A link whose base station is higher than satelliteAltitudeThreshold is an
// NTN link, and is evaluated with the large-scale model of 3GPP TR 38.811,
// "Study on New Radio (NR) to support non-terrestrial networks", v15.4.0,
// September 2020, section 6.6:
//
//   PL = FSPL(d, fc) + CL(alpha, fc) + SF + PL_g + PL_s
//
// -- the free-space path loss over the slant range d (eq. 6.6-2, 6.6-3), the
// clutter loss of tables 6.6.2-1 to 6.6.2-3 (0 dB in LOS), the shadow fading
// with the sigma of the same tables, the atmospheric absorption of eq. 6.6-8
// and the scintillation loss of section 6.6.6. The LOS state is drawn from
// table 6.6.1-1, or fixed (ntnLos). The building entry loss is not modeled:
// the report considers satellite terminals outdoor only, and insideBuilding
// has no effect on NTN links. Every other link is evaluated with the formulas
// of ~StochasticChannelModel and the propagation study selected by
// pathLossType, but its large-scale state is kept per link (below); with no
// base station above the threshold, the model differs from its base type with
// the same pathLossType only in that.
//
// The elevation-dependent table values are taken at the reference elevation
// angle nearest to the actual one, as the report prescribes. Interference and
// the reception decision are those of ~StochasticChannelModel, and so is the
// fading, with integrated sampled Doppler phase for NTN links (satelliteDoppler).
// LOS and shadowing are owned by the UE per (UE, platform) pair on the carrier;
// DL CQI and reception also share fading and its integrated phase history.
// The same holds for a terrestrial link: the UE's model keeps the LOS state
// (dynamicLos/fixedLos), its redraw anchor and the shadowing of each (UE, base
// station) pair and evaluates them whichever end asks, so that the base
// station's DL CQI, the UE's reception and beacon measurements, the UL and the
// interference that base station causes all see one realization, and a UE's
// links to different base stations are independent. Jakes fading is keyed by
// the same pair. A link without a UE identity (a background UE) keeps the
// per-node state of ~StochasticChannelModel in the evaluating model, and the
// background-cell interference path loss (enableExtCellLos) still reads the
// per-node LOS entry of the evaluating model, which the per-link state leaves
// unset (NLOS).
//
// This is a large-scale model with shared Rayleigh/Jakes fading, without the
// report's complete section-6.7 models or a Rician LOS component. Sampled
// frequencies are integrated for NTN phase, but section 6.8.1's complete
// time-varying NTN channel and receiver tracking are not implemented. Faraday
// rotation and weather loss remain outside scope. The satellite antenna is a
// constant gain, or with satelliteBeamwidth the pattern of section 6.4.1 of
// one beam pointing at the platform's nadir; multi-beam layouts, beam steering
// and frequency reuse between beams are not modelled.
// ntnPropagationDelay adds service-link flight time on the actual PHY paths.
//
// Use it on both ends of every NTN link: the base-station NIC (channelModelType)
// and the UE NIC leg on the same carrier (channelModelType, or
// nrChannelModelType for the NR leg of a dual-leg UE NIC). An NTN platform is
// an ordinary ~gNodeB placed at its altitude with its mobility module (e.g.
// mobility.initialZ = 600km, with a LinearMobility for a LEO pass); its phy
// must keep the default txDirection = "OMNI". The NTN link budget uses
// antennaGainSatellite at the platform and antennaGainUeSatellite at the UE,
// the terrestrial one antennGainEnB and antennaGainUe.
//
// Broadcast frames -- among them the beacons the UEs measure for cell
// selection and handover -- reach only the radios within the range of the
// network's channelControl module, which its pMax, sat and alpha parameters
// set to about 14 km by default. It must be extended beyond the slant range of
// the platforms (e.g. pMax = 100000mW, sat = -150dBm), or the UEs never hear
// them. See simulations/ntn for an example.
//
// Coming from Simu5G 1.3.0's NRChannelModel_Hybrid (whose parameter names were
// snake_case, see ~StochasticChannelModel for the renames):
//  - antennaGainEnB_Satellite, antennaGainUe_Satellite -> antennaGainSatellite,
//    antennaGainUeSatellite;
//  - antennaGainEnB_Terrestrial, antennaGainUe_Terrestrial -> antennGainEnB,
//    antennaGainUe;
//  - satelliteAltitudeThreshold, maxSatelliteSlantDistance, terrestrialMaxDistance,
//    ntnScenario and satelliteDoppler keep their names, but the two distance
//    limits are disabled by default;
//  - the LOS state of the NTN links followed dynamicLos/fixedLos (NLOS by
//    default); it is now ntnLos, with fixed LOS by default. Dynamic mode
//    draws one shared state from table 6.6.1-1;
//  - satelliteDoppler takes the velocities from the mobility models;
//    NRChannelModel_Hybrid differenced the positions it had seen, which gave
//    zero between two position updates of a node;
//  - the terrestrial links now use the study selected by pathLossType
//    (TR 38.901 by default); NRChannelModel_Hybrid used TR 36.873;
//  - the LOS state, shadowing and fading of a terrestrial link were kept per
//    node by each end: the UE had one state for all its terrestrial links, and
//    each base station drew its own LOS state for the UE. They now belong to
//    the (UE, base station) pair: the UE keeps the LOS state, the shadowing and
//    the DL fading, the base station the UL fading;
//  - the tables are read at the nearest reference angle and the geometry is
//    spherical; interpolateElevationTables = true and
//    ntnGeometry = "flatElevationSphericalRange" reproduce 1.3.0 geometry, both the
//    path loss and the Doppler speed of satelliteDoppler (eq. 13 on the
//    playground vectors). With the default spherical geometry the Doppler
//    speed is eq. 13 on the sphere instead, up to 9.4% above 1.3.0's for the
//    same mobility configuration;
//  - phase integration and service-link delay are corrections to the old
//    simulator behavior; geometry compatibility does not reproduce old runs;
//  - the minimum elevation, fixed at 10 degrees in 1.3.0, is minElevationAngle.
//
simple NtnChannelModel extends StochasticChannelModel
{
    parameters:
        @class("NtnChannelModel");

        // Propagation study of the terrestrial links
        pathLossType = default("Tr38901");

        //
        // NTN links
        //

        // A base station higher than this (its z coordinate) is an NTN
        // platform. Lower it below the HAPS altitude (8-50 km) to treat HAPS
        // as NTN platforms too.
        double satelliteAltitudeThreshold @unit(m) = default(100km);

        // Environment of the terminals, which selects the LOS probability
        // (table 6.6.1-1) and the shadow fading and clutter loss tables (6.6.2-1:
        // dense urban, 6.6.2-2: urban, 6.6.2-3: suburban and rural)
        string ntnScenario @enum("DenseUrban","Urban","Suburban","Rural") = default("Urban");

        // Which band's columns of tables 6.6.2-1 to 6.6.2-3 apply. The report
        // tabulates the S band (around 2 GHz) and the Ka band (around 20/30 GHz)
        // only; "auto" uses the S-band tables below 6 GHz and the Ka-band ones
        // from 6 GHz up.
        string ntnFrequencyBand @enum("auto","S","Ka") = default("auto");

        // LOS state of the NTN links: "dynamic" draws it from the LOS
        // probability of table 6.6.1-1 at the elevation of the link (and
        // re-draws it, see losElevationDecorrelation); "los" and "nlos" fix it
        // -- e.g. to the LOS operation the report assumes for a UE communicating
        // via satellite (section 7.1). The dynamicLos and fixedLos of the
        // terrestrial links do not apply to NTN links.
        string ntnLos @enum("dynamic","los","nlos") = default("los");

        // How the flat playground is mapped onto the report's spherical Earth
        // (radius 6371 km, section 6.3) to obtain the elevation angle and the
        // slant range of a link:
        //  - "spherical": the horizontal distance between the UE and the platform
        //    is the great-circle distance to the sub-platform point, and the
        //    height difference is the platform altitude; the elevation follows
        //    from that geometry, and the slant range from eq. 6.6-3.
        //  - "flat": the playground is taken literally; the elevation is
        //    atan(height difference / horizontal distance) and the slant range
        //    is the distance between the two positions. A flat playground has
        //    no horizon: the elevation stays positive however far the platform
        //    is, where the sphere puts it below the horizon.
        //  - "flatElevationSphericalRange": the flat elevation, then eq. 6.6-3.
        //    Consistent with neither model except at zenith; this is what
        //    Simu5G 1.3.0's NRChannelModel_Hybrid did, kept to reproduce it.
        // The geometry also decides how the Doppler speed of satelliteDoppler
        // is evaluated; see there.
        string ntnGeometry @enum("spherical","flat","flatElevationSphericalRange") = default("spherical");

        // TR 38.811 takes the table values at the reference elevation angle
        // (10, 20, ..., 90 deg) nearest to the actual one. Setting this
        // interpolates linearly between the reference angles instead, as Simu5G
        // 1.3.0 did; it is not part of the report.
        bool interpolateElevationTables = default(false);

        // Apply the baseline scintillation loss PL_s of section 6.6.6:
        // ionospheric below 6 GHz (see equatorialIonosphericScintillation; only
        // for a platform at least 100 km above the terminal, since a HAPS flies
        // below the ionosphere), tropospheric above 6 GHz (table 6.6.6.2.1-1,
        // up to 1.08 dB at 10 deg)
        bool scintillationLoss = default(true);

        // Whether the UEs are within about +-20 deg of the magnetic equator,
        // the only region where the ionospheric scintillation of section
        // 6.6.6.1.4 applies: PL_s = 1.1 dB * (fc/4 GHz)^-1.5 / sqrt(2), 2.2 dB at
        // 2 GHz. At other latitudes PL_s = 0 dB below 6 GHz.
        bool equatorialIonosphericScintillation = default(false);

        // Zenith attenuation A_zenith(fc) of the atmospheric gases, for
        // PL_g = A_zenith / sin(elevation) (eq. 6.6-8). TR 38.811 refers to
        // Figure 6 of ITU-R P.676 for its value; it is negligible below 10 GHz
        // and mandatory to consider in the Ka band (table 6.10.1-1), where the
        // model warns at startup if it is left at 0 dB. For the reference
        // atmosphere of ITU-R P.676 (mean annual global, sea level) it is about
        // 0.26 dB at 20 GHz and 0.24 dB at 30 GHz (0.04 dB at 2 GHz). 0 dB
        // disables the term.
        double zenithAtmosphericAttenuation @unit(dB) = default(0dB);

        // The LOS state of an NTN link is re-drawn when the UE has moved
        // correlationDistance, and when the elevation of the platform has changed
        // by this much since the last draw (the report gives no temporal LOS
        // model for a moving platform; 10 deg is the resolution of table 6.6.1-1
        // and what Simu5G 1.3.0 used)
        double losElevationDecorrelation @unit(deg) = default(10deg);

        // Spatially consistent large-scale state, in the spirit of the spatial
        // consistency procedure of TR 38.901 section 7.6.3 (UEs close together
        // are blocked by the same buildings). With this set, the LOS state and
        // the shadowing deviate of a UE's link to a base station or platform
        // are fixed random values of that base station and of the
        // correlationDistance x correlationDistance square of the ground the UE
        // is in, and for an NTN link also of its elevation bin
        // (losElevationDecorrelation wide). They are drawn from the run's seed
        // set, the same on every carrier and in whatever order the links are
        // evaluated, so UEs in one square share them and runs with the same seed
        // set see the same field. The LOS state compares the square's value with
        // the LOS probability at the actual distance or elevation; the values
        // jump at the square edges instead of being re-drawn after
        // correlationDistance of movement. Fast fading stays per UE. Background
        // UEs are not affected. Equal in the UE and the base station.
        bool spatialConsistency = default(false);

        // Physical platform gain, read from the platform model by all evaluators:
        // the constant gain of the platform antenna, or with satelliteBeamwidth
        // its gain at the bore sight
        double antennaGainSatellite @unit(dBi) = default(25dBi);
        // Satellite antenna pattern of TR 38.811 v15.4.0 section 6.4.1: the
        // full width (degrees) of the main beam between its two -3 dB points,
        // from which the pattern's ka follows (Tr38811PathLossModel::
        // kaOfBeamwidth(); ka does not depend on the carrier, as the report
        // notes). The beam points at the platform's nadir and moves with it;
        // the normalized pattern 4 |J1(ka sin(eta)) / (ka sin(eta))|^2 at the
        // angle eta between the nadir and the UE is added to
        // antennaGainSatellite in both directions, for the received power, the
        // beacons, the CQI and the interference the platform causes or
        // receives. For example, 4.4127deg is the 3 dB beamwidth that TR 38.821
        // table 6.1.1.1-1 gives with a 30 dBi maximum gain for a 50 km beam of
        // a LEO satellite at 600 km in the S band. Read from the platform
        // model, as antennaGainSatellite. Negative (the default): constant
        // gain. It does not change the coverage, which minElevationAngle and
        // maxSatelliteSlantDistance define.
        double satelliteBeamwidth @unit(deg) = default(-1deg);
        // Physical terminal gain, read from the actual UE model
        double antennaGainUeSatellite @unit(dBi) = default(5dBi);

        // Coverage of the NTN links: a link to a platform seen below this
        // elevation is cut off (attenuation 999 dB), and a UE does not select
        // the platform (see ~ConnectionControlUe dynamicCellAssociation). The
        // tables of TR 38.811 start at 10 deg, which is also its typical
        // minimum terminal elevation. Equal in the UE and the platform.
        double minElevationAngle @unit(deg) = default(10deg);

        // Coverage of the NTN links: a link longer than this slant range is
        // cut off (attenuation 999 dB). Negative disables the check. For example,
        // 600.52km gives a platform at 600 km altitude a footprint of 23.9 km
        // radius with ntnGeometry = "spherical" (26.1 km with
        // "flatElevationSphericalRange", 25.0 km with "flat"). The footprint of
        // the platform is the intersection with minElevationAngle's: the
        // tighter limit defines its radius. Equal in the UE and the platform.
        double maxSatelliteSlantDistance @unit(m) = default(-1m);

        // Doppler speed of the Jakes fading of the NTN links. true: the
        // relative radial speed of the platform and the UE, eq. 13 of Pradhan
        // and Dawadi, Discover Networks 2:24 (2026), |(v_platform - v_UE) . u|
        // with u the unit vector from the UE to the platform, from the
        // velocities the two mobility models report; the fading then uses the
        // Doppler shift f_D = v fc / c (eq. 14). How it is evaluated depends
        // on ntnGeometry:
        //  - "flat" and "flatElevationSphericalRange": on the playground
        //    positions and velocities, as Simu5G 1.3.0 did.
        //  - "spherical": on the points the playground positions map to on the
        //    sphere, which makes it the rate of change of the spherical slant
        //    range. A horizontal mobility speed is then the speed of the
        //    sub-platform point along the Earth's surface, and the platform
        //    itself moves (6371 km + altitude) / 6371 km times faster: a
        //    7.5 km/s playground speed at 600 km is an 8.2 km/s orbit, and the
        //    Doppler speed is up to 9.4% above eq. 13 on the playground
        //    vectors. To model a given orbital speed, configure it times
        //    6371 km / (6371 km + altitude) -- 6.85 km/s for 7.5 km/s at
        //    600 km -- which for a pass over the UE gives the satellite Doppler
        //    of TR 38.811 section 6.7.1.
        // false: the UE speed, as for a terrestrial link, which is the
        // reading of TR 38.811: there a Jakes spectrum describes the UE
        // mobility only (section 6.7.1), and the Doppler of the platform's
        // motion, common to all paths since they leave the platform with no
        // angular spread (table note 8 of section 6.7.2), is a shift of the
        // carrier to be compensated rather than a spread of the fading.
        // This paper-style option changes the multipath spread; it is not a
        // residual carrier-offset or receiver tracking model. Both choices use
        // integrated phase for NTN links. The default assumes compensation of
        // the common satellite shift and retains UE-induced Jakes spread.
        bool satelliteDoppler = default(false);

        // Add service-link slant-range/c flight time to data, feedback and
        // broadcast delivery. false is an explicit zero-delay control.
        bool ntnPropagationDelay = default(true);

        //
        // Terrestrial links
        //

        // The coverage radius of a ground cell: a terrestrial link longer than
        // this (3D distance) is cut off (attenuation 999 dB), in both
        // directions, and a UE does not select the cell (see ~ConnectionControlUe
        // dynamicCellAssociation). Negative disables the check. It belongs to the
        // cell: the UE's channel model and the gNodeB's must have the same value,
        // which is checked the first time the UE evaluates a link of the cell.
        double terrestrialMaxDistance @unit(m) = default(-1m);
}
