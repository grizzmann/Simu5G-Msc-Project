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
        // including the initial ones of INITSTAGE_SINGLE_MOBILITY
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

        EV_INFO << "NtnChannelModel: carrier " << carrierFrequencyGHz_ << " GHz, NTN links use the TR 38.811 "
                << (ntnPathLoss_->getEffectiveBand() == Tr38811PathLossModel::S_BAND ? "S-band" : "Ka-band")
                << " tables of scenario " << par("ntnScenario").stdstringValue()
                << ", NTN platforms are base stations above " << satelliteAltitudeThreshold_ << " m" << endl;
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

void NtnChannelModel::checkPlatformAntenna(MacNodeId bsId)
{
    if (!checkedPlatforms_.insert(bsId).second)
        return;
    PhyBase *bsPhy = dynamic_cast<PhyBase *>(binder_->getPhyByNodeId(bsId));
    if (bsPhy != nullptr && bsPhy->getTxDirection() == ANISOTROPIC)
        throw cRuntimeError("NtnChannelModel: base station %d is above satelliteAltitudeThreshold, i.e. an NTN platform, "
                            "but its transmit antenna is ANISOTROPIC: the sectorial pattern of a terrestrial base station "
                            "does not apply to it. Set its phy's txDirection to \"OMNI\"; the platform antenna gain is "
                            "antennaGainSatellite.", static_cast<int>(num(bsId)));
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
    checkPlatformAntenna(bsId);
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

    // LOS state: drawn on first use, and re-drawn once the UE has moved a
    // correlation distance or the platform has moved losElevationDecorrelation_
    // across the terminal's sky since the last draw
    const double movement = computeCorrelationDistance(key, link.stateCoord);
    auto drawnAt = losElevation_.find(key);
    if (losMap_.find(key) == losMap_.end() || drawnAt == losElevation_.end()
        || movement > correlationDistance_
        || std::fabs(geometry.elevation - drawnAt->second) > losElevationDecorrelation_)
    {
        if (dynamicLos_)
            losMap_[key] = (uniform(0.0, 1.0) <= ntnPathLoss_->losProbability(geometry.elevation));
        else
            losMap_[key] = fixedLos_;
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

NtnChannelModel::ShadowFadingMap *NtnChannelModel::obtainUeNtnShadowingMap(MacNodeId ueId)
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
    return &ueChannelModel->ntnShadowing_;
}

double NtnChannelModel::computeFadingSpeed(const RadioLink& link, double ueSpeed)
{
    if (!satelliteDoppler_ || !isNtnLink(link))
        return ueSpeed;

    Coord ueCoord, bsCoord;
    getEndpoints(link, ueCoord, bsCoord);
    const Coord ueVelocity = getNodeVelocity(link.stateNodeId);
    const Coord bsVelocity = getNodeVelocity(resolveBaseStationId(link));

    const Coord lineOfSight = bsCoord - ueCoord;
    const double distance = lineOfSight.length();
    if (distance <= 0)
        return ueSpeed;

    const double radialSpeed = std::fabs((bsVelocity - ueVelocity) * (lineOfSight / distance));
    EV << "NtnChannelModel::computeFadingSpeed - " << link.stateKey << ": UE speed " << ueSpeed
       << " m/s, relative radial speed " << radialSpeed << " m/s" << endl;
    return radialSpeed;
}

Coord NtnChannelModel::getNodeVelocity(MacNodeId nodeId)
{
    auto it = nodeVelocity_.find(binder_->getNodeModule(nodeId));
    return it != nodeVelocity_.end() ? it->second : Coord::ZERO;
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
    nodeVelocity_[node] = check_and_cast<IMobility *>(obj)->getCurrentVelocity();
}

} //namespace
