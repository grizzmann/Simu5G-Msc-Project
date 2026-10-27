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

#include "simu5g/stack/phy/channelmodel/NtnChannelModel.h"

#include <cmath>
#include <limits>

#include <inet/mobility/contract/IMobility.h>

#include "simu5g/common/binder/Binder.h"
#include "simu5g/stack/phy/PhyBase.h"

namespace simu5g {

using namespace inet;
using namespace omnetpp;

Define_Module(NtnChannelModel);

namespace {

Tr38811PathLossModel::NtnScenario parseNtnScenario(const std::string& value)
{
    if (value == "DenseUrban")
        return Tr38811PathLossModel::DENSE_URBAN;
    if (value == "Urban")
        return Tr38811PathLossModel::URBAN;
    if (value == "Suburban")
        return Tr38811PathLossModel::SUBURBAN;
    if (value == "Rural")
        return Tr38811PathLossModel::RURAL;
    throw cRuntimeError("Unrecognized value in 'ntnScenario' parameter: \"%s\"", value.c_str());
}

Tr38811PathLossModel::FrequencyBand parseFrequencyBand(const std::string& value)
{
    if (value == "auto")
        return Tr38811PathLossModel::AUTO_BAND;
    if (value == "S")
        return Tr38811PathLossModel::S_BAND;
    if (value == "Ka")
        return Tr38811PathLossModel::KA_BAND;
    throw cRuntimeError("Unrecognized value in 'ntnFrequencyBand' parameter: \"%s\"", value.c_str());
}

Tr38811PathLossModel::Geometry parseGeometry(const std::string& value)
{
    if (value == "spherical")
        return Tr38811PathLossModel::SPHERICAL;
    if (value == "flat")
        return Tr38811PathLossModel::FLAT;
    if (value == "flatElevationSphericalRange")
        return Tr38811PathLossModel::FLAT_ELEVATION_SPHERICAL_RANGE;
    throw cRuntimeError("Unrecognized value in 'ntnGeometry' parameter: \"%s\"", value.c_str());
}

} // namespace

NtnChannelModel::~NtnChannelModel()
{
    delete ntnPathLoss_;
}

void NtnChannelModel::initialize(int stage)
{
    StochasticChannelModel::initialize(stage);

    if (stage == inet::INITSTAGE_LOCAL) {
        satelliteAltitudeThreshold_ = par("satelliteAltitudeThreshold");
        minElevationAngle_ = par("minElevationAngle");
        maxSatelliteSlantDistance_ = par("maxSatelliteSlantDistance");
        terrestrialMaxDistance_ = par("terrestrialMaxDistance");
        losElevationDecorrelation_ = par("losElevationDecorrelation");
        antennaGainSatellite_ = par("antennaGainSatellite");
        antennaGainUeSatellite_ = par("antennaGainUeSatellite");
        satelliteDoppler_ = par("satelliteDoppler");

        const std::string ntnLos = par("ntnLos").stdstringValue();
        if (ntnLos == "dynamic")
            ntnDynamicLos_ = true;
        else if (ntnLos == "los" || ntnLos == "nlos") {
            ntnDynamicLos_ = false;
            ntnFixedLos_ = (ntnLos == "los");
        }
        else
            throw cRuntimeError("Unrecognized value in 'ntnLos' parameter: \"%s\"", ntnLos.c_str());

        if (satelliteAltitudeThreshold_ <= 0)
            throw cRuntimeError("NtnChannelModel: satelliteAltitudeThreshold must be positive");
        // a terminal sees no platform at or below its horizon, and eq. 6.6-8
        // diverges there
        if (minElevationAngle_ <= 0 || minElevationAngle_ > 90)
            throw cRuntimeError("NtnChannelModel: minElevationAngle must be in (0, 90] degrees");
        if (losElevationDecorrelation_ <= 0)
            throw cRuntimeError("NtnChannelModel: losElevationDecorrelation must be positive");
        if (par("zenithAtmosphericAttenuation").doubleValue() < 0)
            throw cRuntimeError("NtnChannelModel: zenithAtmosphericAttenuation cannot be negative");

        WATCH(losElevation_);
        WATCH(ntnShadowing_);

        // collect the velocities of the nodes from their mobility reports,
        // starting with the initial ones of INITSTAGE_SINGLE_MOBILITY
        if (satelliteDoppler_)
            getSimulation()->getSystemModule()->subscribe(IMobility::mobilityStateChangedSignal, this);
    }
    else if (stage == INITSTAGE_SIMU5G_POSTLOCAL) {
        // the carrier frequency has just been set by ChannelModelBase::initialize(),
        // in this same stage
        Tr38811PathLossModel::Config config;
        config.scenario = parseNtnScenario(par("ntnScenario").stdstringValue());
        config.band = parseFrequencyBand(par("ntnFrequencyBand").stdstringValue());
        config.geometry = parseGeometry(par("ntnGeometry").stdstringValue());
        config.interpolateElevation = par("interpolateElevationTables");
        config.scintillationLoss = par("scintillationLoss");
        config.equatorialIonosphericScintillation = par("equatorialIonosphericScintillation");
        config.zenithAttenuation = par("zenithAtmosphericAttenuation");

        ntnPathLoss_ = new Tr38811PathLossModel();
        ntnPathLoss_->initialize(this, scenario_, hNodeB_, hUe_, hBuilding_, wStreet_,
                false, 0.0,
                carrierFrequencyHz_, carrierFrequencyGHz_, log10CarrierFrequencyGHz_,
                tolerateMaxDistViolation_);
        ntnPathLoss_->configure(config);

        const bool kaBand = ntnPathLoss_->getEffectiveBand() == Tr38811PathLossModel::KA_BAND;
        EV_INFO << "NtnChannelModel: carrier " << carrierFrequencyGHz_ << " GHz, NTN links use the TR 38.811 "
                << (kaBand ? "Ka-band" : "S-band") << " tables of scenario " << par("ntnScenario").stdstringValue()
                << ", LOS state " << par("ntnLos").stdstringValue() << ", atmospheric absorption ";
        if (config.zenithAttenuation > 0)
            EV_INFO << "with A_zenith = " << config.zenithAttenuation << " dB";
        else
            EV_INFO << "off";
        EV_INFO << ", NTN platforms are base stations above " << satelliteAltitudeThreshold_ << " m" << endl;

        // table 6.10.1-1 marks the atmospheric absorption mandatory in the Ka
        // band and negligible in the S band
        if (kaBand && config.zenithAttenuation == 0.0)
            EV_WARN << "NtnChannelModel: zenithAtmosphericAttenuation is 0 dB, so the NTN links get no atmospheric "
                       "absorption PL_g, which TR 38.811 (table 6.10.1-1) marks mandatory in the Ka band; the reference "
                       "atmosphere of ITU-R P.676 gives a zenith attenuation of about 0.26 dB at 20 GHz and 0.24 dB at 30 GHz"
                    << endl;
    }
    else if (stage == inet::INITSTAGE_LAST && satelliteDoppler_) {
        // A mobility model that moves along segments (RandomWaypointMobility
        // and the other LineSegmentsMobilityBase models) reports its initial
        // position before it has computed its first velocity, so the velocity
        // recorded from that report is zero. Read the velocities again now that
        // every mobility model is initialized: at t = 0 the read moves no model
        // whose first change is not itself scheduled for t = 0.
        for (auto& [node, motion] : nodeMotion_)
            motion.velocity = motion.mobility->getCurrentVelocity();
    }
}

void NtnChannelModel::getEndpoints(const RadioLink& link, Coord& ueCoord, Coord& bsCoord)
{
    if (link.txIsBaseStation) {
        bsCoord = link.txCoord;
        ueCoord = link.rxCoord;
    }
    else {
        bsCoord = link.rxCoord;
        ueCoord = link.txCoord;
    }
}

bool NtnChannelModel::isNtnLink(const RadioLink& link) const
{
    Coord ueCoord, bsCoord;
    getEndpoints(link, ueCoord, bsCoord);
    return bsCoord.z > satelliteAltitudeThreshold_;
}

RadioLink NtnChannelModel::linkFor(UserControlInfo *lteInfo)
{
    RadioLink link = StochasticChannelModel::linkFor(lteInfo);
    // the channel state of an NTN link belongs to the (UE, platform) pair
    if (isNtnLink(link))
        link.stateKey = LinkKey(link.stateNodeId, link.cellId);
    return link;
}

MacNodeId NtnChannelModel::resolveBaseStationId(const RadioLink& link)
{
    if (link.cellId != NODEID_NONE)
        return link.cellId;

    // cellularLink() with UL: the local module is the base station
    if (!link.txIsBaseStation)
        return phy_->getMacNodeId();

    // cellularLink() with DL: the local module is the UE, and only the position
    // of the base station is known. Find the NTN platform at that position.
    Coord ueCoord, bsCoord;
    getEndpoints(link, ueCoord, bsCoord);
    MacNodeId nearest = NODEID_NONE;
    double nearestDistance = std::numeric_limits<double>::max();
    for (const auto& enbInfo : binder_->getEnbList()) {
        PhyBase *bsPhy = dynamic_cast<PhyBase *>(binder_->getPhyByNodeId(enbInfo->id));
        if (bsPhy == nullptr || bsPhy->getCoord().z <= satelliteAltitudeThreshold_)
            continue;
        double distance = bsPhy->getCoord().distance(bsCoord);
        if (distance < nearestDistance) {
            nearestDistance = distance;
            nearest = enbInfo->id;
        }
    }
    if (nearest == NODEID_NONE)
        throw cRuntimeError("NtnChannelModel: no NTN platform found at position (%g, %g, %g)", bsCoord.x, bsCoord.y, bsCoord.z);
    return nearest;
}

void NtnChannelModel::checkPlatform(MacNodeId bsId)
{
    if (!checkedPlatforms_.insert(bsId).second)
        return;
    PhyBase *bsPhy = dynamic_cast<PhyBase *>(binder_->getPhyByNodeId(bsId));
    if (bsPhy == nullptr)
        return;
    if (bsPhy->getTxDirection() == ANISOTROPIC)
        throw cRuntimeError("NtnChannelModel: base station %d is above satelliteAltitudeThreshold, i.e. an NTN platform, "
                            "but its transmit antenna is ANISOTROPIC: the sectorial pattern of a terrestrial base station "
                            "does not apply to it. Set its phy's txDirection to \"OMNI\"; the platform antenna gain is "
                            "antennaGainSatellite.", static_cast<int>(num(bsId)));
    if (dynamic_cast<NtnChannelModel *>(bsPhy->getChannelModel(carrierFrequency_)) == nullptr)
        throw cRuntimeError("NtnChannelModel: the channel model of NTN platform %d on the %g GHz carrier is not an "
                            "NtnChannelModel; both ends of an NTN link must use NtnChannelModel",
                            static_cast<int>(num(bsId)), carrierFrequencyGHz_);
}

void NtnChannelModel::checkUe(MacNodeId ueId)
{
    // The initial cell selection (PhyUe::findCandidateEnb()) measures the
    // beacons with a control info that has no destination id, so the link has
    // no UE id (NODEID_NONE); it is the UE's own channel model that evaluates
    // them, so there is nothing to check. Background UEs have no channel model.
    if (ueId == NODEID_NONE || num(ueId) >= BGUE_MIN_ID || !checkedUes_.insert(ueId).second)
        return;
    obtainUeChannelModel(ueId);
}

double NtnChannelModel::getAttenuation(const RadioLink& link)
{
    if (isNtnLink(link))
        return getNtnAttenuation(link);

    if (terrestrialMaxDistance_ >= 0) {
        double distance = link.txCoord.distance(link.rxCoord);
        if (distance > terrestrialMaxDistance_) {
            // the position history defines the UE speed, so it is kept current
            updatePositionHistory(link.stateNodeId, link.stateCoord);
            EV << "NtnChannelModel::getAttenuation - terrestrial link of " << link.stateKey << " out of coverage (distance "
               << distance << " m > terrestrialMaxDistance " << terrestrialMaxDistance_ << " m)" << endl;
            return ATT_OUT_OF_COVERAGE;
        }
    }
    return StochasticChannelModel::getAttenuation(link);
}

double NtnChannelModel::getNtnAttenuation(const RadioLink& link)
{
    Coord ueCoord, bsCoord;
    getEndpoints(link, ueCoord, bsCoord);
    const MacNodeId bsId = resolveBaseStationId(link);
    checkPlatform(bsId);
    checkUe(link.stateNodeId);
    const LinkKey key(link.stateNodeId, bsId);

    // read before the position history is updated below, as in getRSRP()
    const double speed = computeSpeed(link.stateNodeId, link.stateCoord);

    const Tr38811PathLossModel::LinkGeometry geometry =
        ntnPathLoss_->computeGeometry(getTwoDimDistance(ueCoord, bsCoord), bsCoord.z - ueCoord.z);

    if (geometry.elevation < minElevationAngle_
        || (maxSatelliteSlantDistance_ >= 0 && geometry.slantRange > maxSatelliteSlantDistance_))
    {
        updatePositionHistory(link.stateNodeId, link.stateCoord);
        EV << "NtnChannelModel::getAttenuation - NTN link " << key << " out of coverage: elevation "
           << geometry.elevation << " deg, slant range " << geometry.slantRange << " m" << endl;
        return ATT_OUT_OF_COVERAGE;
    }

    // LOS state (ntnLos): drawn on first use, and re-drawn once the UE has
    // moved a correlation distance or the platform has moved
    // losElevationDecorrelation_ across the terminal's sky since the last draw
    const double movement = computeCorrelationDistance(key, link.stateCoord);
    auto drawnAt = losElevation_.find(key);
    if (losMap_.find(key) == losMap_.end() || drawnAt == losElevation_.end()
        || movement > correlationDistance_
        || std::fabs(geometry.elevation - drawnAt->second) > losElevationDecorrelation_)
    {
        if (ntnDynamicLos_)
            losMap_[key] = (uniform(0.0, 1.0) <= ntnPathLoss_->losProbability(geometry.elevation));
        else
            losMap_[key] = ntnFixedLos_;
        losElevation_[key] = geometry.elevation;
    }
    const bool los = losMap_[key];

    // FSPL + CL + PL_g + PL_s
    const double pathLoss = ntnPathLoss_->pathLoss(geometry, los);
    double attenuation = pathLoss;

    // shadow fading (not applied to background UEs, as for terrestrial links)
    double shadowing = 0.0;
    if (num(link.stateNodeId) < BGUE_MIN_ID && shadowing_) {
        const double sigma = ntnPathLoss_->shadowingStdDev(geometry.elevation, los);
        shadowing = sigma * computeNtnShadowingDeviate(key, link.stateNodeId, speed, link.useUeSideMaps);
        attenuation += shadowing;
    }

    // The link budget code adds antennGainEnB + antennaGainUe to every link;
    // make it add the NTN gains to this one instead
    const double gainDifference = (antennaGainSatellite_ + antennaGainUeSatellite_) - (antennaGainEnB_ + antennaGainUe_);
    attenuation -= gainDifference;

    updatePositionHistory(link.stateNodeId, link.stateCoord);
    updateCorrelationDistance(key, link.stateCoord);

    EV << "NtnChannelModel::getAttenuation - NTN link " << key << ": elevation " << geometry.elevation
       << " deg, slant range " << geometry.slantRange << " m, " << (los ? "LOS" : "NLOS")
       << ", FSPL+CL+PLg+PLs " << pathLoss << " dB, SF " << shadowing
       << " dB, gain correction " << -gainDifference << " dB -> attenuation " << attenuation << " dB" << endl;

    return attenuation;
}

double NtnChannelModel::computeNtnShadowingDeviate(const LinkKey& key, MacNodeId ueId, double speed, bool useUeSideMaps)
{
    // the DL CQI is computed at the platform, but against the shadowing the UE
    // holds for the link
    ShadowFadingMap *deviates = useUeSideMaps ? obtainUeNtnShadowingMap(ueId) : &ntnShadowing_;

    auto it = deviates->find(key);
    if (it == deviates->end()) {
        const double z = normal(0.0, 1.0);
        (*deviates)[key] = std::make_pair(NOW, z);
        return z;
    }

    // re-drawn as StochasticChannelModel::computeShadowing() re-draws the
    // shadowing: through an exponential average window, once the UE has
    // travelled a correlation distance
    const double time = (NOW - it->second.first).dbl();
    const double space = time * speed;
    if (space > correlationDistance_) {
        const double a = exp(-0.5 * (space / correlationDistance_));
        const double z = a * it->second.second + sqrt(1 - pow(a, 2)) * normal(0.0, 1.0);
        it->second = std::make_pair(NOW, z);
        return z;
    }
    return it->second.second;
}

NtnChannelModel *NtnChannelModel::obtainUeChannelModel(MacNodeId ueId)
{
    PhyBase *uePhy = nullptr;
    for (const auto& ueInfo : binder_->getUeList()) {
        if (ueInfo->id == ueId) {
            uePhy = ueInfo->phy;
            break;
        }
    }
    if (uePhy == nullptr)
        throw cRuntimeError("NtnChannelModel: UE %d not found", static_cast<int>(num(ueId)));

    auto *ueChannelModel = dynamic_cast<NtnChannelModel *>(uePhy->getChannelModel(carrierFrequency_));
    if (ueChannelModel == nullptr)
        throw cRuntimeError("NtnChannelModel: the channel model of UE %d on the %g GHz carrier is not an NtnChannelModel; "
                            "both ends of an NTN link must use NtnChannelModel", static_cast<int>(num(ueId)), carrierFrequencyGHz_);
    return ueChannelModel;
}

NtnChannelModel::ShadowFadingMap *NtnChannelModel::obtainUeNtnShadowingMap(MacNodeId ueId)
{
    return &obtainUeChannelModel(ueId)->ntnShadowing_;
}

double NtnChannelModel::computeFadingSpeed(const RadioLink& link, double ueSpeed)
{
    if (!satelliteDoppler_ || !isNtnLink(link))
        return ueSpeed;

    Coord ueCoord, bsCoord;
    getEndpoints(link, ueCoord, bsCoord);
    const double speed = radialSpeed(ueCoord, bsCoord,
            getNodeVelocity(link.stateNodeId), getNodeVelocity(resolveBaseStationId(link)), *ntnPathLoss_);
    EV << "NtnChannelModel::computeFadingSpeed - " << link.stateKey << ": UE speed " << ueSpeed
       << " m/s, relative radial speed " << speed << " m/s" << endl;
    return speed;
}

double NtnChannelModel::radialSpeed(const Coord& ueCoord, const Coord& bsCoord, const Coord& ueVelocity, const Coord& bsVelocity)
{
    const Coord lineOfSight = bsCoord - ueCoord;
    const double distance = lineOfSight.length();
    if (distance <= 0)
        return 0.0;
    // the relative velocity projected onto the unit vector of the line of sight
    return std::fabs((bsVelocity - ueVelocity) * (lineOfSight / distance));
}

double NtnChannelModel::radialSpeed(const Coord& ueCoord, const Coord& bsCoord,
        const Coord& ueVelocity, const Coord& bsVelocity, const Tr38811PathLossModel& pathLossModel)
{
    // "flat" and "flatElevationSphericalRange" take the elevation from the
    // playground positions as they are, and so the Doppler speed: the paper's
    // eq. 13 on the playground vectors, which is what Simu5G 1.3.0 computed.
    // The slant range of flatElevationSphericalRange is eq. 6.6-3 evaluated at
    // the flat elevation, not the distance between two moving points, so its
    // rate of change is not a radial speed: it would be 9% short of eq. 13 at
    // zenith and 80% short at 10 deg.
    if (pathLossModel.getConfig().geometry != Tr38811PathLossModel::SPHERICAL)
        return radialSpeed(ueCoord, bsCoord, ueVelocity, bsVelocity);

    // "spherical": eq. 13 on the points the playground positions map to on
    // the sphere, i.e. the rate of change of the spherical slant range
    const Coord displacement = bsCoord - ueCoord;
    const Coord relativeVelocity = bsVelocity - ueVelocity;
    const double horizontalDistance = std::hypot(displacement.x, displacement.y);
    const double horizontalDistanceRate = horizontalDistance > 0.0
            ? (displacement.x * relativeVelocity.x + displacement.y * relativeVelocity.y) / horizontalDistance
            : 0.0;
    return std::fabs(pathLossModel.slantRangeRate(horizontalDistance, displacement.z,
            horizontalDistanceRate, relativeVelocity.z));
}

Coord NtnChannelModel::getNodeVelocity(MacNodeId nodeId)
{
    auto it = nodeMotion_.find(binder_->getNodeModule(nodeId));
    return it != nodeMotion_.end() ? it->second.velocity : Coord::ZERO;
}

void NtnChannelModel::receiveSignal(cComponent *source, simsignal_t signalID, cObject *obj, cObject *details)
{
    if (signalID != IMobility::mobilityStateChangedSignal)
        return;

    // only the cellular nodes, whose positions the channel model sees -- not
    // e.g. the background UEs, whose mobility modules live inside a gNodeB
    cModule *node = check_and_cast<cModule *>(source)->getParentModule();
    if (node == nullptr || node->findSubmodule("cellularNic") == -1)
        return;

    // The mobility model has just updated itself and is reporting it, so
    // reading its velocity now does not make it move again
    NodeMotion& motion = nodeMotion_[node];
    motion.mobility = check_and_cast<IMobility *>(obj);
    motion.velocity = motion.mobility->getCurrentVelocity();
}

} //namespace
