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
 * - its LOS state, drawn from table 6.6.1-1 (or fixed, as configured with
 *   dynamicLos/fixedLos), and re-drawn when the UE has moved a correlation
 *   distance or the elevation has changed by losElevationDecorrelation since
 *   the last draw;
 * - FSPL + clutter loss + atmospheric absorption + scintillation, and the
 *   shadow fading with the sigma of tables 6.6.2-1 to 6.6.2-3;
 * - the antenna gains of the NTN link budget (antennaGainSatellite at the
 *   platform, antennaGainUeSatellite at the UE) instead of the terrestrial
 *   ones.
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
 * Both ends of an NTN link must use this channel model on that carrier: the
 * downlink CQI computed at the platform reads the shadowing the UE holds for
 * the link.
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

    // Per cellular node: its velocity as of its last mobility update, for
    // satelliteDoppler (collected only when that is enabled)
    std::map<const cModule *, inet::Coord> nodeVelocity_;

    // NTN platforms whose antenna configuration has been checked
    std::set<MacNodeId> checkedPlatforms_;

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

  protected:
    /*
     * The base-class link, keyed by the (UE, base station) pair if the base
     * station is an NTN platform.
     */
    RadioLink linkFor(UserControlInfo *lteInfo) override;

    /*
     * With satelliteDoppler, the magnitude of the relative velocity of the two
     * ends of an NTN link along the line of sight; the UE speed otherwise.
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
     * An NTN platform transmits with the antenna gain antennaGainSatellite;
     * the sectorial pattern of a terrestrial base station would be applied to
     * it on top of that if it were configured as ANISOTROPIC, so that is rejected.
     */
    void checkPlatformAntenna(MacNodeId bsId);

    /*
     * Velocity of a node as of its last mobility update; zero for a node whose
     * mobility has not reported one.
     */
    inet::Coord getNodeVelocity(MacNodeId nodeId);

  public:
    using cListener::receiveSignal;

    /*
     * With satelliteDoppler, records the velocity of a cellular node whenever
     * its mobility model reports a move. The velocity is read from the mobility
     * model while it reports, as ChannelAccess reads the position: asking a
     * moving mobility model for its velocity at any other time makes it move.
     */
    void receiveSignal(cComponent *source, simsignal_t signalID, cObject *obj, cObject *details) override;
};

} //namespace

#endif
