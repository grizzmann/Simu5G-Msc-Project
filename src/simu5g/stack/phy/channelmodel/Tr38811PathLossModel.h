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

#ifndef STACK_PHY_CHANNELMODEL_TR38811PATHLOSSMODEL_H_
#define STACK_PHY_CHANNELMODEL_TR38811PATHLOSSMODEL_H_

#include "simu5g/stack/phy/channelmodel/PathLossModel.h"

namespace simu5g {

/**
 * Large-scale propagation model of 3GPP TR 38.811, "Study on New Radio (NR) to
 * support non-terrestrial networks", v15.4.0, September 2020, section 6.6, for
 * the link between a non-terrestrial platform (a satellite or a HAPS) and a
 * ground terminal:
 *
 *   PL   = PL_b + PL_g + PL_s + PL_e                               (6.6-1)
 *   PL_b = FSPL(d, fc) + SF + CL(alpha, fc)                        (6.6-4)
 *   FSPL(d, fc) = 32.45 + 20 log10(fc) + 20 log10(d)               (6.6-2)
 *
 * with d the slant range in meters, fc the carrier frequency in GHz and alpha
 * the elevation angle of the platform as seen from the terminal.
 *
 * computePathLoss() returns all the deterministic terms: the free-space path
 * loss, the clutter loss CL of tables 6.6.2-1 to 6.6.2-3 (0 dB in LOS), the
 * atmospheric absorption PL_g of eq. 6.6-8 and the scintillation loss PL_s of
 * section 6.6.6. The shadow fading SF ~ N(0, sigma_SF^2) is drawn by the owning
 * channel model with the sigma getShadowingStdDev() returns, exactly as for the
 * terrestrial studies. The building entry loss PL_e is not modeled: TR 38.811
 * considers satellite terminals outdoor only (section 6.1.2; "O2I penetration
 * loss: No" for every satellite deployment of table 6.10.1-1).
 *
 * The elevation-dependent quantities -- LOS probability (table 6.6.1-1),
 * sigma_SF and CL (tables 6.6.2-1 to 6.6.2-3) and the tropospheric
 * scintillation (table 6.6.6.2.1-1) -- are given at the reference elevation
 * angles 10, 20, ..., 90 degrees. They are taken at the reference angle nearest
 * to alpha, as sections 6.6.1 and 6.6.2 prescribe; an angle exactly halfway
 * between two reference angles takes the higher one, and angles outside
 * [10, 90] take the nearest end of the table. Linear interpolation between the
 * reference angles can be selected instead (Config::interpolateElevation). It
 * is not part of the report; it reproduces what Simu5G 1.3.0's
 * NRChannelModel_Hybrid did.
 *
 * The tables exist for the S band (around 2 GHz) and the Ka band (around 20 GHz
 * DL, 30 GHz UL) only. Which one applies is a configuration setting; its
 * automatic selection uses the S-band tables below 6 GHz and the Ka-band ones
 * from 6 GHz up, which is a convention of this model -- the report gives no
 * rule for frequencies between or beyond the two bands.
 *
 * Geometry. The report models the Earth as a sphere of radius 6371 km
 * (section 6.3) and relates the slant range to the platform altitude h0 and the
 * elevation angle by
 *
 *   d = sqrt(R_E^2 sin^2(alpha) + h0^2 + 2 h0 R_E) - R_E sin(alpha)    (6.6-3)
 *
 * The simulation playground is flat, so computeGeometry() needs a rule to map a
 * playground position onto that sphere (Config::geometry):
 *  - SPHERICAL (the default): the horizontal playground distance between the
 *    terminal and the platform is the great-circle distance between the
 *    terminal and the sub-platform point, and the height difference is the
 *    platform altitude h0. alpha follows from that geometry, and d from eq.
 *    6.6-3 at that alpha -- which is the actual distance between the two
 *    points of the sphere model.
 *  - FLAT: the playground is taken literally: alpha = atan(h0 / horizontal
 *    distance), and d is the Euclidean distance between the two positions.
 *  - FLAT_ELEVATION_SPHERICAL_RANGE: alpha as for FLAT, then d from eq. 6.6-3
 *    at that alpha. This mixes the two models (the resulting d is neither the
 *    playground distance nor the spherical one, except at zenith); it is what
 *    Simu5G 1.3.0's NRChannelModel_Hybrid did, and is offered only to
 *    reproduce results obtained with it.
 * Both spherical variants treat the terminal as lying on the Earth's surface,
 * as eq. 6.6-3 does, with h0 taken as the platform height above the terminal.
 *
 * Only the carrier frequency is read from the terrestrial deployment-scenario
 * parameters PathLossModel::initialize() receives; the NTN-specific settings
 * come from configure().
 */
class Tr38811PathLossModel : public PathLossModel
{
  public:
    // The environment of the terminal, which selects the LOS-probability and
    // shadow fading/clutter loss tables. Suburban and rural share their tables.
    enum NtnScenario
    {
        DENSE_URBAN, URBAN, SUBURBAN, RURAL
    };

    // Which band's columns of tables 6.6.2-1 to 6.6.2-3 apply. AUTO_BAND
    // selects the S band below 6 GHz and the Ka band from 6 GHz up.
    enum FrequencyBand
    {
        AUTO_BAND, S_BAND, KA_BAND
    };

    // How a playground position is mapped onto the report's spherical Earth;
    // see the class comment.
    enum Geometry
    {
        SPHERICAL, FLAT, FLAT_ELEVATION_SPHERICAL_RANGE
    };

    struct Config
    {
        NtnScenario scenario = URBAN;
        FrequencyBand band = AUTO_BAND;
        Geometry geometry = SPHERICAL;

        // Interpolate the elevation tables linearly instead of taking the
        // nearest reference angle (not part of TR 38.811; see the class comment)
        bool interpolateElevation = false;

        // Apply the scintillation loss PL_s of section 6.6.6
        bool scintillationLoss = true;

        // Whether the terminals are within about +-20 degrees of the magnetic
        // equator, the only region where the ionospheric scintillation model of
        // section 6.6.6.1.4 applies (elsewhere PL_s = 0 below 6 GHz)
        bool equatorialIonosphericScintillation = false;

        // Zenith attenuation A_zenith(fc) of the atmospheric gases, in dB, for
        // eq. 6.6-8. TR 38.811 refers to Figure 6 of ITU-R P.676 for it and does
        // not tabulate it itself, so it is a setting; 0 disables PL_g.
        double zenithAttenuation = 0;
    };

    // Elevation angle and slant range of a terminal-platform link
    struct LinkGeometry
    {
        double elevation = 0;       // degrees above the terminal's local horizontal plane
        double slantRange = 0;      // meters
        double platformHeight = 0;  // h0, the height of the platform above the terminal, meters
    };

    // Earth radius of section 6.3: "The Earth is approximated as a true sphere
    // with radius of 6371 km"
    static constexpr double EARTH_RADIUS = 6371.0e3;

    // A platform at least this high above the terminal (meters) is spaceborne,
    // and its link crosses the ionosphere: the ionospheric scintillation of
    // section 6.6.6.1 applies to it. An airborne platform (8 to 50 km
    // according to table 4.5-1 and section 5.3.3; up to 20 km in deployment D5
    // of table 5.3.5-1) flies below the ionosphere, so its link gets no
    // ionospheric scintillation. The
    // report draws the line qualitatively ("spaceborne BS above the ionosphere",
    // section 6.8.2); 100 km separates the two kinds of platform with margin.
    static constexpr double SPACEBORNE_MIN_HEIGHT = 100.0e3;

    /*
     * Set the NTN-specific settings. Can be called before or after
     * initialize().
     */
    void configure(const Config& config) { config_ = config; }
    const Config& getConfig() const { return config_; }

    /*
     * The band whose tables are in effect, with AUTO_BAND resolved against the
     * carrier frequency; S_BAND or KA_BAND.
     */
    FrequencyBand getEffectiveBand() const;

    // ---- PathLossModel ----
    // The link geometry is derived from the two distances: the horizontal
    // distance is d2D, the platform height above the terminal sqrt(d3D^2 - d2D^2).

    /*
     * FSPL + CL + PL_g + PL_s, in dB; see pathLoss().
     */
    double computePathLoss(double d3D, double d2D, bool los) override;
    double computeLosProbability(double d3D, double d2D) override;
    double getShadowingStdDev(double d3D, double d2D, bool losState) override;

    /*
     * The satellite antenna pattern of section 6.4.1 is not modeled -- it needs
     * a beam layout, which the simulation does not have; the owning channel
     * model applies a constant platform antenna gain instead. Always 0.
     */
    double computeAngularAttenuation(double hAngle, double vAngle) override { return 0.0; }

    // ---- the individual terms, used by the owning channel model ----

    /*
     * Elevation angle, slant range and platform height of a link, from the
     * horizontal distance between the terminal and the platform and the height
     * of the platform above the terminal (h0), both in meters, according to
     * Config::geometry.
     */
    LinkGeometry computeGeometry(double horizontalDistance, double heightDifference) const;

    /*
     * Whether a link of this geometry is within the coverage of its platform: the
     * platform is seen at or above minElevation (degrees) and, if maxSlantRange
     * (meters) is not negative, no farther than that. The footprint of the
     * platform on the ground is the set of terminal positions satisfying both;
     * the tighter limit defines its radius. A link outside it has no usable
     * signal (NtnChannelModel gives it ATT_OUT_OF_COVERAGE).
     */
    static bool isCovered(const LinkGeometry& geometry, double minElevation, double maxSlantRange);

    /*
     * Normalized gain (linear, at most 1) of the satellite antenna pattern of
     * section 6.4.1, a typical reflector antenna with a circular aperture:
     *
     *   G(theta) = 1                                          for theta = 0
     *   G(theta) = 4 |J1(ka sin(theta)) / (ka sin(theta))|^2   for 0 < |theta| <= 90 deg
     *
     * with theta (degrees) the angle from the bore sight of the main beam, J1
     * the Bessel function of the first kind and first order, a the radius of
     * the circular aperture and k = 2 pi f / c; the report notes that ka, the
     * number of wavelengths in the circumference of the aperture, is
     * independent of the operating frequency. The gain is 0 at the zeros of J1.
     */
    static double satelliteAntennaPattern(double offBoresight, double ka);

    /*
     * The ka of satelliteAntennaPattern() for a main beam beamwidth (degrees)
     * wide between its two -3 dB points: ka = x / sin(beamwidth / 2), with x
     * the argument at which (2 J1(x) / x)^2 = 1/2 (x = 1.6163). beamwidth must
     * be in (0, 180) degrees.
     */
    static double kaOfBeamwidth(double beamwidth);

    /*
     * Angle (degrees) at the platform between its nadir and the direction of
     * the terminal, for a link of this model's geometry: with SPHERICAL, the
     * law of sines in the triangle of the Earth's centre, the terminal on the
     * surface and the platform h0 above it, sin(eta) = R cos(alpha) / (R + h0);
     * with FLAT and FLAT_ELEVATION_SPHERICAL_RANGE, whose elevation is that of
     * the flat playground, 90 deg - alpha. It is the off-bore-sight angle of
     * satelliteAntennaPattern() for a beam pointing at the nadir.
     */
    double nadirAngle(const LinkGeometry& geometry) const;

    /*
     * Signed time derivative of computeGeometry(...).slantRange, in m/s, for
     * every geometry. The distance and height are in meters; their rates are in
     * m/s in the same playground coordinates. Positive means the link is
     * lengthening. NtnChannelModel uses it as the Doppler speed of the
     * SPHERICAL geometry only (see NtnChannelModel::radialSpeed()).
     */
    double slantRangeRate(double horizontalDistance, double heightDifference,
            double horizontalDistanceRate, double heightDifferenceRate) const;

    /*
     * Slant range in meters between a ground terminal and a platform at
     * altitude h0 (meters) seen at the given elevation (degrees); eq. 6.6-3.
     */
    static double slantRange(double elevation, double h0);

    /*
     * Free-space path loss in dB at the given slant range (meters); eq. 6.6-2.
     */
    double freeSpacePathLoss(double slantRange) const;

    /*
     * Clutter loss CL(alpha, fc) in dB; tables 6.6.2-1 to 6.6.2-3. "When the UE
     * is in LOS condition, clutter loss is negligible and should be set to 0 dB."
     */
    double clutterLoss(double elevation, bool los) const;

    /*
     * Standard deviation sigma_SF of the shadow fading in dB; tables 6.6.2-1
     * to 6.6.2-3.
     */
    double shadowingStdDev(double elevation, bool los) const;

    /*
     * LOS probability, between 0 and 1; table 6.6.1-1.
     */
    double losProbability(double elevation) const;

    /*
     * Attenuation by atmospheric gases PL_g = A_zenith(fc) / sin(alpha), in dB;
     * eq. 6.6-8. Requires a positive elevation.
     */
    double atmosphericLoss(double elevation) const;

    /*
     * Scintillation loss PL_s in dB; section 6.6.6. Below 6 GHz the
     * ionospheric baseline of section 6.6.6.1.4: A_IS = P_fluc(4 GHz)
     * (fc/4)^-1.5 / sqrt(2) with P_fluc(4 GHz) = 1.1 dB for terminals within
     * about +-20 degrees of the magnetic equator, 0 dB elsewhere -- and only
     * for a spaceborne platform, i.e. one at least SPACEBORNE_MIN_HEIGHT above
     * the terminal (platformHeight, meters), whose link crosses the ionosphere.
     * Above 6 GHz the tropospheric baseline of section 6.6.6.2.1, table
     * 6.6.6.2.1-1, which every platform gets, since the troposphere lies below
     * the lowest HAPS. At exactly 6 GHz neither applies.
     */
    double scintillationLoss(double elevation, double platformHeight) const;

    /*
     * Every deterministic term of eq. 6.6-1 for a link of the given geometry:
     * FSPL + CL + PL_g + PL_s, in dB. The shadow fading is not included.
     */
    double pathLoss(const LinkGeometry& geometry, bool los) const;

  protected:
    /*
     * Value of a table given at the reference elevation angles 10, 20, ..., 90
     * degrees, for the given elevation: at the nearest reference angle, or
     * linearly interpolated when Config::interpolateElevation is set.
     */
    double lookup(const double (&table)[9], double elevation) const;

    /*
     * Geometry of a link given by the PathLossModel distance pair.
     */
    LinkGeometry geometryFromDistances(double d3D, double d2D) const;

    Config config_;
};

} //namespace

#endif
