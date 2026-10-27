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

#ifndef STACK_PHY_CHANNELMODEL_NTNCHANNELMODEL_H_
#define STACK_PHY_CHANNELMODEL_NTNCHANNELMODEL_H_

#include <set>

#include "simu5g/stack/phy/channelmodel/StochasticChannelModel.h"
#include "simu5g/stack/phy/channelmodel/Tr38811PathLossModel.h"

namespace inet { class IMobility; }

namespace simu5g {

using namespace omnetpp;

/**
 * Channel model for networks that mix non-terrestrial and terrestrial base
 * stations: every link to a base station above the satelliteAltitudeThreshold
 * altitude (a satellite or a HAPS) is evaluated with the large-scale model of
 * 3GPP TR 38.811 v15.4.0 section 6.6 (Tr38811PathLossModel), every other link
 * exactly as StochasticChannelModel evaluates it with the propagation study
 * selected by pathLossType. The fading, interference, SINR assembly and
 * reception decision are the shared ones.
 *
 * What an NTN link gets:
 * - the elevation angle and slant range of the link, from the positions of
 *   the two ends (see Tr38811PathLossModel for how the flat playground is
 *   mapped onto the report's spherical Earth);
 * - a coverage check: a link whose elevation is below minElevationAngle, or
 *   whose slant range exceeds maxSatelliteSlantDistance, is cut off with
 *   ATT_OUT_OF_COVERAGE;
 * - its LOS state, drawn from table 6.6.1-1 or fixed as ntnLos selects (the
 *   dynamicLos/fixedLos of the terrestrial links do not apply to it), and
 *   re-drawn when the UE has moved a correlation distance or the elevation has
 *   changed by losElevationDecorrelation since the last draw;
 * - FSPL + clutter loss + atmospheric absorption + scintillation, and the
 *   shadow fading with the sigma of tables 6.6.2-1 to 6.6.2-3;
 * - the antenna gains of the NTN link budget (antennaGainSatellite at the
 *   platform, antennaGainUeSatellite at the UE) instead of the terrestrial
 *   ones;
 * - with satelliteDoppler, the relative radial speed of its two ends as the
 *   Doppler speed of its Jakes fading (see computeFadingSpeed()).
 *
 * Channel state is per link. An NTN link keys its LOS state, shadowing and
 * fading by the (UE, base station) pair, so a UE that sees several platforms
 * has an independent realization towards each -- unlike the cellular links of
 * StochasticChannelModel, whose degenerate {UE, UE} key it leaves untouched
 * for terrestrial links.
 *
 * The shadow fading of an NTN link is sigma_SF(alpha, LOS) * z, with z a
 * standard normal deviate per link that evolves with the UE's movement exactly
 * as StochasticChannelModel's shadowing does (redrawn through an exponential
 * average window once the UE has travelled a correlation distance). Factoring
 * the sigma out keeps the marginal distribution N(0, sigma_SF^2) the report
 * prescribes while the elevation of a moving platform changes the sigma; with
 * a constant sigma it is the base model's process, drawing the same random
 * numbers at the same times.
 *
 * Antenna gains. The link budget code shared with the terrestrial links (RSRP,
 * SINR, and the interference contributions) adds the terrestrial antenna gains
 * antennGainEnB and antennaGainUe to every link. For an NTN link the attenuation
 * returned by getAttenuation() is therefore reduced by the difference
 * (antennaGainSatellite + antennaGainUeSatellite) - (antennGainEnB + antennaGainUe),
 * which makes every one of those paths apply the NTN gains. As in the base
 * model, all channel models of a carrier are assumed to share their antenna
 * gain parameters.
 *
 * Doppler. With satelliteDoppler, the speed whose Doppler shift f_D = v fc / c
 * drives the Jakes fading of an NTN link is the relative radial speed of the
 * platform and the UE, eq. 13 of Pradhan and Dawadi, Discover Networks 2:24
 * (2026): |(v_platform - v_UE) . u|, with u the unit vector from the UE to the
 * platform (radialSpeed()). With ntnGeometry "flat" and
 * "flatElevationSphericalRange" it is evaluated on the playground positions
 * and velocities, as Simu5G 1.3.0 did; with "spherical", on the points the
 * playground maps them to on the sphere, which makes it the rate of change of
 * the spherical slant range. The velocities are the ones the mobility models
 * of the two nodes report (receiveSignal()); the UE speed of the terrestrial
 * links keeps coming from the position history of the base model. It is
 * applied to every path the fading is evaluated on -- RSRP, SINR and the
 * background-UE SINR of StochasticChannelModel::getSINR_bgUe(). The mobility
 * of a background UE is not followed (receiveSignal() only follows nodes with
 * a cellularNic), so its velocity counts as zero.
 *
 * Both ends of an NTN link must use this channel model on that carrier: the
 * downlink CQI computed at the platform reads the shadowing the UE holds for
 * the link. Each instance checks the channel model of a peer once, when it
 * first evaluates a link to it (checkPlatform(), checkUe()).
 */
class NtnChannelModel : public StochasticChannelModel, public cListener
{
  public:
    // Attenuation returned for a link that is out of coverage, in dB
    static constexpr double ATT_OUT_OF_COVERAGE = 999.0;

  protected:
    // TR 38.811 formulas of the NTN links; owned, created in initialize()
    Tr38811PathLossModel *ntnPathLoss_ = nullptr;

    // a base station higher than this (m) is an NTN platform
    double satelliteAltitudeThreshold_ = 0;

    // coverage limits of the NTN links; a negative distance disables the check
    double minElevationAngle_ = 0;          // degrees
    double maxSatelliteSlantDistance_ = -1; // m

    // coverage limit of the terrestrial links (3D distance); negative disables it
    double terrestrialMaxDistance_ = -1;    // m

    // LOS state of the NTN links (ntnLos): drawn from table 6.6.1-1, or fixed
    // to ntnFixedLos_
    bool ntnDynamicLos_ = true;
    bool ntnFixedLos_ = true;

    // elevation change (degrees) after which the LOS state of an NTN link is re-drawn
    double losElevationDecorrelation_ = 0;

    // antenna gains of the NTN link budget (dBi)
    double antennaGainSatellite_ = 0;
    double antennaGainUeSatellite_ = 0;

    // use the relative radial speed of the platform as the Jakes Doppler speed
    bool satelliteDoppler_ = false;

    // Per NTN link: the elevation (degrees) at which its LOS state was last drawn
    std::map<LinkKey, double> losElevation_;

    // Per NTN link: the standard normal deviate z of its shadowing, and when it
    // was last updated (the shadow fading is sigma_SF * z)
    ShadowFadingMap ntnShadowing_;

    // Per cellular node: its mobility model, and its velocity as of its last
    // mobility report; for satelliteDoppler (collected only when that is enabled)
    struct NodeMotion
    {
        inet::IMobility *mobility = nullptr;
        inet::Coord velocity;
    };
    std::map<const cModule *, NodeMotion> nodeMotion_;

    // NTN platforms, and UEs, whose configuration has been checked
    std::set<MacNodeId> checkedPlatforms_;
    std::set<MacNodeId> checkedUes_;

  public:
    ~NtnChannelModel() override;

    void initialize(int stage) override;

    /*
     * Attenuation of a link: the TR 38.811 model for a link to an NTN platform,
     * StochasticChannelModel's for any other.
     */
    double getAttenuation(const RadioLink& link) override;

    /*
     * Whether a link has an NTN platform at its base-station end.
     */
    bool isNtnLink(const RadioLink& link) const;

    /*
     * The TR 38.811 formulas this model evaluates NTN links with.
     */
    const Tr38811PathLossModel *getNtnPathLossModel() const { return ntnPathLoss_; }

    /*
     * Relative radial speed of the two ends of a link in the playground, in
     * m/s: the magnitude of the component of the velocity of the platform
     * relative to the UE along the line of sight, eq. 13 of Pradhan and Dawadi,
     * Discover Networks 2:24 (2026),
     *
     *   v = |(bsVelocity - ueVelocity) . (bsCoord - ueCoord)| / |bsCoord - ueCoord|
     *
     * -- the speed at which the two approach or recede from each other, whose
     * Doppler shift v fc / c the UE sees on the platform's carrier. 0 if the
     * two positions coincide, where the line of sight is undefined.
     */
    static double radialSpeed(const inet::Coord& ueCoord, const inet::Coord& bsCoord,
            const inet::Coord& ueVelocity, const inet::Coord& bsVelocity);

    /*
     * The Doppler speed of an NTN link, in m/s, for the geometry the
     * propagation model is configured with (Config::geometry), from playground
     * positions and velocities:
     *  - FLAT and FLAT_ELEVATION_SPHERICAL_RANGE: eq. 13 on the playground
     *    vectors, i.e. radialSpeed() above, which is what Simu5G 1.3.0
     *    computed. The slant range of FLAT_ELEVATION_SPHERICAL_RANGE is not the
     *    distance between two moving points, so its rate of change is not used.
     *  - SPHERICAL: eq. 13 on the points the playground positions map to on
     *    the sphere, i.e. the magnitude of the rate of change of the spherical
     *    slant range (Tr38811PathLossModel::slantRangeRate()). A horizontal
     *    playground velocity is then the velocity of the sub-platform point on
     *    the Earth's surface, and the platform itself moves (R_E + h0) / R_E
     *    times faster: a 7.5 km/s playground speed at 600 km altitude is an
     *    8.2 km/s orbit, and the result is up to 9.4% above eq. 13 on the
     *    playground vectors (the excess is largest near zenith).
     */
    static double radialSpeed(const inet::Coord& ueCoord, const inet::Coord& bsCoord,
            const inet::Coord& ueVelocity, const inet::Coord& bsVelocity,
            const Tr38811PathLossModel& pathLossModel);

  protected:
    /*
     * The base-class link, keyed by the (UE, base station) pair if the base
     * station is an NTN platform.
     */
    RadioLink linkFor(UserControlInfo *lteInfo) override;

    /*
     * With satelliteDoppler, the relative radial speed of the two ends of an
     * NTN link (radialSpeed(), with the velocities their mobility models have
     * reported); the UE speed otherwise.
     */
    double computeFadingSpeed(const RadioLink& link, double ueSpeed) override;

    /*
     * The TR 38.811 attenuation of an NTN link.
     */
    virtual double getNtnAttenuation(const RadioLink& link);

    /*
     * The standard normal deviate of the shadowing of an NTN link; see the class
     * comment.
     */
    virtual double computeNtnShadowingDeviate(const LinkKey& key, MacNodeId ueId, double speed, bool useUeSideMaps);

    /*
     * The channel model of a UE on this carrier, which must be an
     * NtnChannelModel (throws otherwise).
     */
    NtnChannelModel *obtainUeChannelModel(MacNodeId ueId);

    /*
     * The NTN shadowing map held by the channel model of a UE on this carrier.
     */
    ShadowFadingMap *obtainUeNtnShadowingMap(MacNodeId ueId);

    /*
     * The base station of a link: its cellId, or, for a link built by
     * cellularLink() (which leaves it unset), the local module or the NTN
     * platform at the base-station end.
     */
    MacNodeId resolveBaseStationId(const RadioLink& link);

    /*
     * Positions of the UE end and of the base-station end of a cellular link.
     */
    static void getEndpoints(const RadioLink& link, inet::Coord& ueCoord, inet::Coord& bsCoord);

    /*
     * Checks an NTN platform the first time a link to it is evaluated: it
     * transmits with the antenna gain antennaGainSatellite, and the sectorial
     * pattern of a terrestrial base station would be applied to it on top of
     * that if it were configured as ANISOTROPIC, so that is rejected; and its
     * channel model on this carrier must be an NtnChannelModel.
     */
    void checkPlatform(MacNodeId bsId);

    /*
     * Checks, the first time a link of a UE to an NTN platform is evaluated,
     * that the channel model of the UE on this carrier is an NtnChannelModel.
     * Background UEs have no channel model, and the beacon measurements of the
     * initial cell selection (PhyUe::findCandidateEnb()) carry no UE id;
     * neither is checked.
     */
    void checkUe(MacNodeId ueId);

    /*
     * Velocity of a node as of its last mobility report; zero for a node whose
     * mobility has not reported one.
     */
    inet::Coord getNodeVelocity(MacNodeId nodeId);

  public:
    using cListener::receiveSignal;

    /*
     * With satelliteDoppler, records the velocity of a cellular node whenever
     * its mobility model reports a move. The velocity is read from the mobility
     * model while it reports, as ChannelAccess reads the position: asking a
     * moving mobility model for its velocity at any other time makes it move
     * first. The initial report of a mobility model that moves along segments
     * (RandomWaypointMobility and the other LineSegmentsMobilityBase models)
     * precedes the computation of its first velocity, so the velocities are
     * read once more at INITSTAGE_LAST, when no model moves yet.
     */
    void receiveSignal(cComponent *source, simsignal_t signalID, cObject *obj, cObject *details) override;
};

} //namespace

#endif
