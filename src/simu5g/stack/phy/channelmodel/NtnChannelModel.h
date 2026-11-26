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
#include "simu5g/stack/phy/channelmodel/DopplerPhase.h"

namespace simu5g {

using namespace omnetpp;

/**
 * Mixed terrestrial/NTN channel with the large-scale terms of 3GPP TR 38.811
 * v15.4.0 section 6.6 and the shared Simu5G reception/fading abstraction.
 * Base stations strictly above satelliteAltitudeThreshold select NTN;
 * terrestrial links use the base model's propagation and fading formulas.
 *
 * The UE owns LOS, its movement/elevation redraw anchors and the normalized
 * shadowing deviate for each (UE, platform, carrier) link. CQI, reception and
 * interference consult that same large-scale state. Fixed LOS is the default;
 * dynamic mode draws from table 6.6.1-1. Temporal rules remain modeling choices.
 *
 * The UE also owns the large-scale state of each of its terrestrial links, one
 * per (UE, base station, carrier): the base model's LOS state, its redraw
 * anchor and its shadowing, which the UE's channel model evaluates whichever
 * end asks (getTerrestrialAttenuation()). A base station's DL CQI, the UE's
 * reception and beacon measurements, the UL and the interference that base
 * station causes therefore use one realization per link, and the links of a
 * UE to different base stations are independent. Their Jakes fading is keyed
 * by the same pair. A link without a UE identity (a background UE) keeps the
 * base model's per-node state in the evaluating model.
 *
 * getAttenuation() returns propagation plus shadowing. Antenna gains come from
 * the actual platform's antennaGainSatellite and actual UE's
 * antennaGainUeSatellite through configureAntennaGains(), including ordinary
 * interference budgets. Other propagation/state settings must agree between
 * endpoints; mismatches are rejected. Platform antennas must be OMNI here. The
 * platform gain is constant unless the platform's satelliteBeamwidth is set:
 * then antennaGainSatellite is the bore-sight gain of a beam pointing at the
 * platform's nadir, and the normalized pattern of TR 38.811 v15.4.0 section
 * 6.4.1 at the angle between the nadir and the UE is added to it on every
 * path that obtains the gains here (received power, beacons, CQI and
 * interference).
 *
 * The default assumes a compensated common satellite shift: the Jakes paths
 * of an NTN link turn with the reported displacement of the UE, as those of a
 * terrestrial link (StochasticChannelModel::computeJakesPhase()), so DL CQI and
 * reception see one phase. satelliteDoppler=true is the optional
 * Pradhan/Dawadi section-3.2.5 paper extension: relative radial speed drives
 * Jakes spread, its Doppler frequency integrated with a trapezoidal rule over
 * the evaluation times (also used for motionSource "positionHistory"). It is
 * not a carrier-offset/receiver tracking model or the complete TR 38.811 fading.
 * Flat modes retain the Cartesian projection; spherical mode uses the mapped
 * spherical range rate, with mobility speed interpreted as surface speed.
 *
 * With ntnPropagationDelay=true, actual PHY unicast (including feedback) and
 * LteChannelControl broadcast delivery add selected slant range / c, using
 * positions at emission. There is no feeder link or in-flight orbit solution.
 * Background UEs remain outside the validated study scope.
 */
class NtnChannelModel : public StochasticChannelModel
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
    bool ntnDynamicLos_ = false;
    bool ntnFixedLos_ = true;

    // elevation change (degrees) after which the LOS state of an NTN link is re-drawn
    double losElevationDecorrelation_ = 0;

    // antenna gains of the NTN link budget (dBi)
    double antennaGainSatellite_ = 0;
    double antennaGainUeSatellite_ = 0;

    // ka of the section-6.4.1 pattern of this platform's antenna, from
    // satelliteBeamwidth; negative: constant gain antennaGainSatellite_
    double satelliteBeamKa_ = -1;

    // use the relative radial speed of the platform as the Jakes Doppler speed
    bool satelliteDoppler_ = false;

    bool ntnPropagationDelay_ = true;

    // spatially consistent large-scale state (spatialConsistency): the LOS
    // state and shadowing deviate of a UE's link are functions of the base
    // station, the ground square of the UE and (NTN) the elevation bin, hashed
    // from the run's seed set
    bool spatialConsistency_ = false;
    uint64_t spatialSeed_ = 0;
    // UEs whose channel model has been checked to use the same setting
    std::set<MacNodeId> spatialCheckedUes_;

    // Owned by the UE on this carrier, for every evaluator of this physical
    // link. The redraw anchors belong to the same owner as the random draw.
    struct LosState {
        bool los;
        inet::Coord position;
        double elevation;
    };
    std::map<LinkKey, LosState> ntnLosState_;
    std::map<LinkKey, DopplerPhase> ntnDopplerPhase_;
    std::set<LinkKey> checkedLinks_;

    // Per NTN link: the standard normal deviate z of its shadowing, and when it
    // was last updated (the shadow fading is sigma_SF * z)
    ShadowFadingMap ntnShadowing_;
    // UE path length at the last draw, measured from mobility reports rather
    // than inferred from its current speed and the age of the draw.
    std::map<LinkKey, double> ntnShadowingDistance_;

    // NTN platforms, and UEs, whose configuration has been checked
    std::set<MacNodeId> checkedPlatforms_;
    std::set<MacNodeId> checkedUes_;
    // terrestrial base stations whose coverage limit has been compared with this model's
    std::set<MacNodeId> checkedCells_;
    // terrestrial links whose parameters have been compared with those of their UE's model
    std::set<LinkKey> checkedTerrestrialLinks_;

  public:
    ~NtnChannelModel() override;

    void initialize(int stage) override;

    /*
     * Attenuation of a link: the TR 38.811 model for a link to an NTN platform,
     * StochasticChannelModel's for any other.
     */
    double getAttenuation(const RadioLink& link) override;

    /*
     * Whether the link lies within the coverage of its base station: for an NTN
     * platform, seen at or above minElevationAngle and within
     * maxSatelliteSlantDistance (Tr38811PathLossModel::isCovered()); for any
     * other base station, within terrestrialMaxDistance. These are the links
     * getAttenuation() gives ATT_OUT_OF_COVERAGE. Without side effects on the
     * channel state; the first call for a terrestrial base station also checks
     * that it has the same terrestrialMaxDistance (checkTerrestrialCoverage()).
     */
    bool isInCoverage(UserControlInfo *lteInfo) override;

    void configureAntennaGains(RadioLink& link) override;

    /*
     * Normalized gain (dB, at most 0) of this platform's antenna towards the UE
     * end of an NTN link: the section-6.4.1 pattern (satelliteBeamKa_) at the
     * nadir angle of the link (Tr38811PathLossModel::nadirAngle()). Only for a
     * platform with satelliteBeamwidth set.
     */
    double satelliteBeamGain(const RadioLink& link);

    simtime_t getPropagationDelay(const RadioLink& link) override;
    bool mayAddPropagationDelay() const override;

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
     * station is an NTN platform or the UE has an identity (isUeOwned()). The
     * link of an initial cell scan, which gives no destination, is the
     * evaluating UE's.
     */
    RadioLink linkFor(UserControlInfo *lteInfo) override;

    /*
     * With satelliteDoppler, the relative radial speed of the two ends of an
     * NTN link (radialSpeed(), with the velocities their mobility models have
     * reported); the reported UE speed for other NTN links, and the supplied
     * base-model UE speed for terrestrial links.
     */
    double computeFadingSpeed(const RadioLink& link, double ueSpeed) override;

    /*
     * For an NTN link with satelliteDoppler, or with motionSource
     * "positionHistory", the integral over the evaluation times of the Doppler
     * frequency of computeFadingSpeed(), which every path weights with the
     * cosine of its angle of arrival; for the other links the base class's
     * phase of the displacement of the UE.
     */
    bool computeJakesPhase(const RadioLink& link, double frequency, inet::Coord& phase) override;

    bool computeNtnLos(const LinkKey& key, const inet::Coord& ueCoord, double elevation);
    NtnChannelModel *platformChannelModel(MacNodeId bsId);
    void checkLinkParameters(const LinkKey& key, NtnChannelModel *ue, NtnChannelModel *platform);

    /*
     * Whether the link is within the coverage of its base station; see
     * isInCoverage().
     */
    bool isLinkCovered(const RadioLink& link);

    /*
     * The coverage radius of a terrestrial cell belongs to the cell: both
     * directions of a link, and the UE's cell scan, must use the same
     * terrestrialMaxDistance, or the uplink would reach where the downlink does
     * not. The first time this model evaluates a link of a base station, which
     * has an NtnChannelModel on this carrier, its terrestrialMaxDistance must
     * equal this model's (throws otherwise). A base station with another channel
     * model has no limit to compare with.
     */
    void checkTerrestrialCoverage(const RadioLink& link);

    /*
     * The TR 38.811 attenuation of an NTN link.
     */
    virtual double getNtnAttenuation(const RadioLink& link);

    /*
     * The attenuation of a terrestrial link within coverage: the base model's,
     * evaluated by the channel model of the link's UE with the state it holds
     * for the (UE, base station) pair (see the class comment). A link without a
     * UE identity, one whose base station is not known (terrestrialBaseStationId()),
     * and one whose UE has no NtnChannelModel on this carrier are evaluated here
     * with this model's state, as by the base model.
     */
    virtual double getTerrestrialAttenuation(const RadioLink& link);

    /*
     * The base station of a terrestrial link: its cellId, or, for a link built by
     * cellularLink() with UL, the local module; NODEID_NONE for one built by
     * cellularLink() with DL, which gives only the position of the base station.
     */
    MacNodeId terrestrialBaseStationId(const RadioLink& link);

    /*
     * The channel model of a UE on this carrier if it is an NtnChannelModel,
     * nullptr otherwise or if the UE is not found.
     */
    NtnChannelModel *findUeChannelModel(MacNodeId ueId);

    /*
     * The UE's channel model evaluates the large-scale terms of a terrestrial
     * link for both ends, with its own parameters: the first time this model
     * (a base station's) evaluates the link, the parameters of those terms must
     * equal the UE model's (throws otherwise).
     */
    void checkTerrestrialLinkParameters(const LinkKey& key, NtnChannelModel *ue);

    /*
     * The standard normal deviate of the shadowing of an NTN link; see the class
     * comment.
     */
    virtual double computeNtnShadowingDeviate(const LinkKey& key, MacNodeId ueId, double travelledDistance, bool useUeSideMaps);

    /*
     * spatialConsistency: a uniform deviate in (0, 1) that depends only on the
     * run's seed set, the stream (LOS or shadowing, terrestrial or NTN), the base
     * station, the correlationDistance square of the ground containing the UE
     * position, and the elevation bin (0 for terrestrial links). Every
     * evaluator of the link, on every carrier, gets the same value, whatever the
     * order of the evaluations.
     */
    double spatialUniform(int stream, MacNodeId bsId, const inet::Coord& ueCoord, int elevationBin) const;

    /*
     * spatialConsistency: a standard normal deviate with the same dependencies
     * as spatialUniform() (Box-Muller from two of its streams).
     */
    double spatialNormal(int stream, MacNodeId bsId, const inet::Coord& ueCoord, int elevationBin) const;

    /*
     * spatialConsistency: the attenuation of a terrestrial link of a UE, with
     * the LOS state and the shadowing drawn by spatialUniform()/spatialNormal()
     * for the UE's position, evaluated with the base model's formulas.
     */
    double getSpatialTerrestrialAttenuation(const RadioLink& link, MacNodeId bsId);

    /*
     * spatialConsistency: the UE's channel model must use the same setting as
     * this one, or the two ends of its links would see different states
     * (throws otherwise; checked once per UE).
     */
    void checkSpatialConsistency(MacNodeId ueId);

    /*
     * The channel model of a UE on this carrier, which must be an
     * NtnChannelModel (throws otherwise).
     */
    NtnChannelModel *obtainUeChannelModel(MacNodeId ueId);

    /*
     * Whether the state of the NTN links of a UE is held by the channel model
     * of that UE: true for an ordinary UE; false for a background UE, which
     * has no channel model, and for a link without a UE identity (NODEID_NONE,
     * as a legacy coordinate-only caller builds it). Links that are not
     * UE-owned keep their state in the evaluating model, unchecked.
     */
    static bool isUeOwned(MacNodeId ueId);

    /*
     * The channel model that owns the LOS state and the shadowing of the NTN
     * links of a UE on this carrier, and gives the UE antenna gain: the UE's
     * own (obtainUeChannelModel()) if isUeOwned(), this one otherwise.
     */
    NtnChannelModel *ueOwner(MacNodeId ueId);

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
     * channel model on this carrier must be an NtnChannelModel. The antenna
     * is taken from the platform PHY's txDirection parameter, which is valid
     * at any initialization stage, unlike PhyBase::getTxDirection().
     */
    void checkPlatform(MacNodeId bsId);

    /*
     * Checks, the first time a link of a UE to an NTN platform is evaluated,
     * that the channel model of the UE on this carrier is an NtnChannelModel.
     * Only UE-owned links are checked (isUeOwned()); normal initial candidate
     * scans recover the local UE identity.
     */
    void checkUe(MacNodeId ueId);
};

} //namespace

#endif
