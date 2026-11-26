//
//                  Simu5G
//
// Copyright (C) 2012-2021 Giovanni Nardini, Giovanni Stea, Antonio Virdis et al. (University of Pisa)
// Copyright (C) 2022-2026 Giovanni Nardini, Giovanni Stea et al. (University of Pisa)
//
// This file is part of a software released under the license included in file
// "license.pdf". Please read LICENSE and README files before using it.
// The above files and the present reference are part of the software itself,
// and cannot be removed from it.
//

#include "simu5g/stack/phy/channelmodel/Tr38811PathLossModel.h"

#include <algorithm>
#include <cmath>

namespace simu5g {

namespace {

// All tables below are given at the reference elevation angles
// 10, 20, 30, 40, 50, 60, 70, 80 and 90 degrees, in this order.

// Table 6.6.1-1: LOS probability, per table of the terminal environment
const double LOS_PROBABILITY[3][9] = {
    { 0.282, 0.331, 0.398, 0.468, 0.537, 0.612, 0.738, 0.820, 0.981 },  // dense urban
    { 0.246, 0.386, 0.493, 0.613, 0.726, 0.805, 0.919, 0.968, 0.992 },  // urban
    { 0.782, 0.869, 0.919, 0.929, 0.935, 0.940, 0.949, 0.952, 0.998 },  // suburban and rural
};

// Tables 6.6.2-1 (dense urban), 6.6.2-2 (urban) and 6.6.2-3 (suburban and
// rural): the columns of one band. CL is given for NLOS only; it is 0 dB in LOS.
struct ShadowFadingClutterLoss
{
    double sigmaLos[9];   // sigma_SF in LOS, dB
    double sigmaNlos[9];  // sigma_SF in NLOS, dB
    double clutterLoss[9];  // CL in NLOS, dB
};

const ShadowFadingClutterLoss SF_CL[3][2] = {
    {   // Table 6.6.2-1: dense urban
        {   // S band
            { 3.5, 3.4, 2.9, 3.0, 3.1, 2.7, 2.5, 2.3, 1.2 },
            { 15.5, 13.9, 12.4, 11.7, 10.6, 10.5, 10.1, 9.2, 9.2 },
            { 34.3, 30.9, 29.0, 27.7, 26.8, 26.2, 25.8, 25.5, 25.5 },
        },
        {   // Ka band
            { 2.9, 2.4, 2.7, 2.4, 2.4, 2.7, 2.6, 2.8, 0.6 },
            { 17.1, 17.1, 15.6, 14.6, 14.2, 12.6, 12.1, 12.3, 12.3 },
            { 44.3, 39.9, 37.5, 35.8, 34.6, 33.8, 33.3, 33.0, 32.9 },
        },
    },
    {   // Table 6.6.2-2: urban
        {   // S band
            { 4, 4, 4, 4, 4, 4, 4, 4, 4 },
            { 6, 6, 6, 6, 6, 6, 6, 6, 6 },
            { 34.3, 30.9, 29.0, 27.7, 26.8, 26.2, 25.8, 25.5, 25.5 },
        },
        {   // Ka band
            { 4, 4, 4, 4, 4, 4, 4, 4, 4 },
            { 6, 6, 6, 6, 6, 6, 6, 6, 6 },
            { 44.3, 39.9, 37.5, 35.8, 34.6, 33.8, 33.3, 33.0, 32.9 },
        },
    },
    {   // Table 6.6.2-3: suburban and rural
        {   // S band
            { 1.79, 1.14, 1.14, 0.92, 1.42, 1.56, 0.85, 0.72, 0.72 },
            { 8.93, 9.08, 8.78, 10.25, 10.56, 10.74, 10.17, 11.52, 11.52 },
            { 19.52, 18.17, 18.42, 18.28, 18.63, 17.68, 16.50, 16.30, 16.30 },
        },
        {   // Ka band
            { 1.9, 1.6, 1.9, 2.3, 2.7, 3.1, 3.0, 3.6, 0.4 },
            { 10.7, 10.0, 11.2, 11.6, 11.8, 10.8, 10.8, 10.8, 10.8 },
            { 29.5, 24.6, 21.9, 20.0, 18.7, 17.8, 17.2, 16.9, 16.8 },
        },
    },
};

// Table 6.6.6.2.1-1: tropospheric attenuation in dB with 99% probability at
// 20 GHz in Toulouse, the baseline PL_s of system-level simulations above 6 GHz
const double TROPOSPHERIC_SCINTILLATION[9] = {
    1.08, 0.48, 0.30, 0.22, 0.17, 0.13, 0.12, 0.12, 0.12
};

// Peak-to-peak ionospheric fluctuation at 4 GHz, in dB: the 99% level of the
// P3 curve of figure 6.6.6.1.4-1, the baseline of section 6.6.6.1.4
const double IONOSPHERIC_PFLUC_4GHZ = 1.1;

// Which of the three table sets serves a scenario
int tableIndex(Tr38811PathLossModel::NtnScenario scenario)
{
    switch (scenario) {
        case Tr38811PathLossModel::DENSE_URBAN: return 0;
        case Tr38811PathLossModel::URBAN: return 1;
        case Tr38811PathLossModel::SUBURBAN:
        case Tr38811PathLossModel::RURAL: return 2;
    }
    throw cRuntimeError("Tr38811PathLossModel: unknown NTN scenario %d", scenario);
}

inline double deg2rad(double deg) { return deg * M_PI / 180.0; }
inline double rad2deg(double rad) { return rad * 180.0 / M_PI; }

} // namespace

Tr38811PathLossModel::FrequencyBand Tr38811PathLossModel::getEffectiveBand() const
{
    if (config_.band != AUTO_BAND)
        return config_.band;
    return carrierFrequencyGHz_ < 6.0 ? S_BAND : KA_BAND;
}

double Tr38811PathLossModel::lookup(const double (&table)[9], double elevation) const
{
    if (config_.interpolateElevation) {
        if (elevation <= 10.0)
            return table[0];
        if (elevation >= 90.0)
            return table[8];
        double position = (elevation - 10.0) / 10.0;
        int lower = static_cast<int>(std::floor(position));
        double fraction = position - lower;
        return table[lower] + fraction * (table[lower + 1] - table[lower]);
    }

    // nearest reference angle; halfway takes the higher one
    int index = static_cast<int>(std::floor((elevation - 10.0) / 10.0 + 0.5));
    index = std::max(0, std::min(8, index));
    return table[index];
}

bool Tr38811PathLossModel::isCovered(const LinkGeometry& geometry, double minElevation, double maxSlantRange)
{
    return !(geometry.elevation < minElevation) && !(maxSlantRange >= 0 && geometry.slantRange > maxSlantRange);
}

double Tr38811PathLossModel::satelliteAntennaPattern(double offBoresight, double ka)
{
    if (std::fabs(offBoresight) > 90.0)
        throw cRuntimeError("Tr38811PathLossModel: the satellite antenna pattern of section 6.4.1 is defined up to "
                            "90 degrees from the bore sight, not at %g degrees", offBoresight);
    const double x = ka * std::sin(deg2rad(std::fabs(offBoresight)));
    // 2 J1(x) / x = 1 - x^2 / 8 + O(x^4): 1 to double precision below 1e-8
    if (x < 1e-8)
        return 1.0;
    const double amplitude = 2.0 * ::j1(x) / x;
    return amplitude * amplitude;
}

double Tr38811PathLossModel::kaOfBeamwidth(double beamwidth)
{
    if (!(beamwidth > 0.0 && beamwidth < 180.0))
        throw cRuntimeError("Tr38811PathLossModel: the 3 dB beamwidth of a satellite antenna must be in (0, 180) "
                            "degrees, not %g", beamwidth);
    // the half-power argument of the main lobe, by bisection: (2 J1(x) / x)^2
    // decreases from 1 at x = 0 to 0 at the first zero of J1 (3.83), and is
    // 0.79 at x = 1 and 0.33 at x = 2
    double lo = 1.0, hi = 2.0;
    for (int i = 0; i < 200 && hi - lo > 1e-15; i++) {
        const double mid = 0.5 * (lo + hi);
        const double amplitude = 2.0 * ::j1(mid) / mid;
        (amplitude * amplitude > 0.5 ? lo : hi) = mid;
    }
    return 0.5 * (lo + hi) / std::sin(deg2rad(beamwidth / 2.0));
}

double Tr38811PathLossModel::nadirAngle(const LinkGeometry& geometry) const
{
    if (config_.geometry == SPHERICAL)
        return rad2deg(std::asin(EARTH_RADIUS * std::cos(deg2rad(geometry.elevation)) / (EARTH_RADIUS + geometry.platformHeight)));
    return 90.0 - geometry.elevation;
}

Tr38811PathLossModel::LinkGeometry Tr38811PathLossModel::computeGeometry(double horizontalDistance, double heightDifference) const
{
    LinkGeometry geometry;
    const double h0 = heightDifference;
    geometry.platformHeight = h0;

    switch (config_.geometry) {
        case SPHERICAL: {
            // The terminal on the surface of the sphere, the platform at h0 above
            // the point at central angle gamma from it. In the terminal's local
            // frame the vector to the platform has a vertical component
            // (R + h0) cos(gamma) - R and a horizontal one (R + h0) sin(gamma);
            // the vertical one is rewritten with 1 - cos(gamma) = 2 sin^2(gamma/2)
            // to avoid the cancellation between two terms of the order of R.
            const double gamma = horizontalDistance / EARTH_RADIUS;
            const double s = std::sin(gamma / 2.0);
            const double vertical = h0 * std::cos(gamma) - 2.0 * EARTH_RADIUS * s * s;
            const double horizontal = (EARTH_RADIUS + h0) * std::sin(gamma);
            geometry.elevation = rad2deg(std::atan2(vertical, horizontal));
            geometry.slantRange = slantRange(geometry.elevation, h0);
            break;
        }
        case FLAT:
            geometry.elevation = rad2deg(std::atan2(h0, horizontalDistance));
            geometry.slantRange = std::sqrt(horizontalDistance * horizontalDistance + h0 * h0);
            break;
        case FLAT_ELEVATION_SPHERICAL_RANGE:
            // as Simu5G 1.3.0's NRChannelModel_Hybrid: the flat elevation, clamped
            // to [0, 90] degrees, then eq. 6.6-3
            geometry.elevation = std::max(0.0, std::min(90.0, rad2deg(std::atan2(h0, horizontalDistance))));
            geometry.slantRange = slantRange(geometry.elevation, h0);
            break;
        default:
            throw cRuntimeError("Tr38811PathLossModel: unknown geometry %d", config_.geometry);
    }
    return geometry;
}

double Tr38811PathLossModel::slantRangeRate(double horizontalDistance, double heightDifference,
        double horizontalDistanceRate, double heightDifferenceRate) const
{
    const LinkGeometry geometry = computeGeometry(horizontalDistance, heightDifference);
    const double distance = geometry.slantRange;
    if (distance <= 0.0)
        return 0.0;

    const double h = heightDifference;
    switch (config_.geometry) {
        case SPHERICAL: {
            // d^2 = h^2 + 4 R (R + h) sin^2(s / (2 R)), with s the
            // playground distance mapped to the sub-platform surface arc.
            const double gamma = horizontalDistance / EARTH_RADIUS;
            const double sinHalfGamma = std::sin(gamma / 2.0);
            return ((EARTH_RADIUS + h) * std::sin(gamma) * horizontalDistanceRate
                    + (h + 2.0 * EARTH_RADIUS * sinHalfGamma * sinHalfGamma) * heightDifferenceRate) / distance;
        }
        case FLAT:
            return (horizontalDistance * horizontalDistanceRate + h * heightDifferenceRate) / distance;
        case FLAT_ELEVATION_SPHERICAL_RANGE: {
            // Differentiate eq. 6.6-3 including the changing flat elevation,
            // sin(alpha) = h / hypot(s, h) for a platform above the terminal.
            // A negative height has its elevation clamped to zero instead.
            const double flatDistance = std::hypot(horizontalDistance, h);
            const double sinElevationRate = h > 0.0
                    ? horizontalDistance * (horizontalDistance * heightDifferenceRate - h * horizontalDistanceRate)
                            / (flatDistance * flatDistance * flatDistance)
                    : 0.0;
            const double root = distance + EARTH_RADIUS * std::sin(deg2rad(geometry.elevation));
            return ((EARTH_RADIUS + h) * heightDifferenceRate - EARTH_RADIUS * distance * sinElevationRate) / root;
        }
        default:
            throw cRuntimeError("Tr38811PathLossModel: unknown geometry %d", config_.geometry);
    }
}

double Tr38811PathLossModel::slantRange(double elevation, double h0)
{
    // eq. 6.6-3: d = sqrt(R_E^2 sin^2(alpha) + h0^2 + 2 h0 R_E) - R_E sin(alpha)
    const double sinAlpha = std::sin(deg2rad(elevation));
    return std::sqrt(EARTH_RADIUS * EARTH_RADIUS * sinAlpha * sinAlpha + h0 * h0 + 2.0 * h0 * EARTH_RADIUS)
           - EARTH_RADIUS * sinAlpha;
}

double Tr38811PathLossModel::freeSpacePathLoss(double slantRange) const
{
    // eq. 6.6-2: FSPL(d, fc) = 32.45 + 20 log10(fc) + 20 log10(d), fc in GHz, d in m
    return 32.45 + 20.0 * log10CarrierFrequencyGHz_ + 20.0 * std::log10(slantRange);
}

double Tr38811PathLossModel::clutterLoss(double elevation, bool los) const
{
    if (los)
        return 0.0;
    const int band = getEffectiveBand() == S_BAND ? 0 : 1;
    return lookup(SF_CL[tableIndex(config_.scenario)][band].clutterLoss, elevation);
}

double Tr38811PathLossModel::shadowingStdDev(double elevation, bool los) const
{
    const int band = getEffectiveBand() == S_BAND ? 0 : 1;
    const ShadowFadingClutterLoss& columns = SF_CL[tableIndex(config_.scenario)][band];
    return lookup(los ? columns.sigmaLos : columns.sigmaNlos, elevation);
}

double Tr38811PathLossModel::losProbability(double elevation) const
{
    return lookup(LOS_PROBABILITY[tableIndex(config_.scenario)], elevation);
}

double Tr38811PathLossModel::atmosphericLoss(double elevation) const
{
    if (config_.zenithAttenuation == 0.0)
        return 0.0;
    if (elevation <= 0.0)
        throw cRuntimeError("Tr38811PathLossModel: atmospheric absorption (eq. 6.6-8) is undefined at elevation %g deg", elevation);
    // eq. 6.6-8: PL_A(alpha, f) = A_zenith(f) / sin(alpha)
    return config_.zenithAttenuation / std::sin(deg2rad(elevation));
}

double Tr38811PathLossModel::scintillationLoss(double elevation, double platformHeight) const
{
    if (!config_.scintillationLoss)
        return 0.0;

    // "Ionosphere propagation shall only be considered for frequencies below
    // 6 GHz"; the model is valid only within about +-20 degrees of the magnetic
    // equator, and PL_s = 0 is applied at every other latitude. Only the link
    // to a spaceborne platform crosses the ionosphere (see SPACEBORNE_MIN_HEIGHT).
    if (carrierFrequencyGHz_ < 6.0) {
        if (!config_.equatorialIonosphericScintillation || platformHeight < SPACEBORNE_MIN_HEIGHT)
            return 0.0;
        // eq. 6.6-13 with the frequency scaling of step 2: A_IS = P_fluc / sqrt(2),
        // P_fluc = P_fluc(4 GHz) (fc/4)^-1.5 -- 2.2 dB at 2 GHz
        return IONOSPHERIC_PFLUC_4GHZ * std::pow(carrierFrequencyGHz_ / 4.0, -1.5) / std::sqrt(2.0);
    }

    // "Tropospheric propagation shall only be considered for frequencies above
    // 6 GHz"
    if (carrierFrequencyGHz_ > 6.0)
        return lookup(TROPOSPHERIC_SCINTILLATION, elevation);

    return 0.0;
}

double Tr38811PathLossModel::pathLoss(const LinkGeometry& geometry, bool los) const
{
    return freeSpacePathLoss(geometry.slantRange)
           + clutterLoss(geometry.elevation, los)
           + atmosphericLoss(geometry.elevation)
           + scintillationLoss(geometry.elevation, geometry.platformHeight);
}

Tr38811PathLossModel::LinkGeometry Tr38811PathLossModel::geometryFromDistances(double d3D, double d2D) const
{
    return computeGeometry(d2D, std::sqrt(std::max(0.0, d3D * d3D - d2D * d2D)));
}

double Tr38811PathLossModel::computePathLoss(double d3D, double d2D, bool los)
{
    return pathLoss(geometryFromDistances(d3D, d2D), los);
}

double Tr38811PathLossModel::computeLosProbability(double d3D, double d2D)
{
    return losProbability(geometryFromDistances(d3D, d2D).elevation);
}

double Tr38811PathLossModel::getShadowingStdDev(double d3D, double d2D, bool losState)
{
    return shadowingStdDev(geometryFromDistances(d3D, d2D).elevation, losState);
}

} //namespace
