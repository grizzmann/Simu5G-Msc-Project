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

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>

#include <inet/mobility/contract/IMobility.h>

#include "simu5g/common/binder/Binder.h"
#include "simu5g/stack/phy/PhyBase.h"
#include "simu5g/stack/phy/channelmodel/NodeMotionRegistry.h"

namespace simu5g {

using namespace inet;
using namespace omnetpp;

Define_Module(NtnChannelModel);

namespace {

// streams of the spatially consistent large-scale state (spatialConsistency)
enum SpatialStream {
    SPATIAL_TN_LOS = 1,
    SPATIAL_TN_SHADOWING = 2,
    SPATIAL_NTN_LOS = 3,
    SPATIAL_NTN_SHADOWING = 4,
    // offset of the second uniform of a normal deviate
    SPATIAL_SECOND_UNIFORM = 1000,
};

// the splitmix64 finalizer: a bijective mix of a 64-bit word
uint64_t mix64(uint64_t x)
{
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

} // namespace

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
        spatialConsistency_ = par("spatialConsistency");
        if (spatialConsistency_) {
            const char *seedset = getEnvir()->getConfigEx()->getVariable(CFGVAR_SEEDSET);
            spatialSeed_ = (seedset != nullptr) ? std::strtoull(seedset, nullptr, 10) : 0;
        }
        antennaGainSatellite_ = par("antennaGainSatellite");
        antennaGainUeSatellite_ = par("antennaGainUeSatellite");
        // a negative beamwidth keeps the constant gain; kaOfBeamwidth() rejects
        // 0 and 180 degrees or more
        const double satelliteBeamwidth = par("satelliteBeamwidth");
        satelliteBeamKa_ = satelliteBeamwidth < 0 ? -1 : Tr38811PathLossModel::kaOfBeamwidth(satelliteBeamwidth);
        satelliteDoppler_ = par("satelliteDoppler");
        ntnPropagationDelay_ = par("ntnPropagationDelay");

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

        WATCH(ntnShadowing_);

        // NTN links use the reported velocities with any motionSource; the
        // base class has acquired the registry for motionSource "mobility"
        if (nodeMotion_ == nullptr)
            nodeMotion_ = NodeMotionRegistry::acquire();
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

        // interference with flight time needs the emissions of the past slots
        if (ntnPropagationDelay_)
            binder_->enableInterferenceHistory(true);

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
    // Initial candidate scans omit the destination in UserControlInfo, but
    // the evaluating UE already has its actual PHY identity.
    if (link.stateNodeId == NODEID_NONE && link.txIsBaseStation) {
        link.stateNodeId = link.rxId = phy_->getMacNodeId();
    }
    // the channel state of an NTN link belongs to the (UE, platform) pair, and
    // that of a terrestrial link of a UE to the (UE, base station) pair
    if (isNtnLink(link) || (isUeOwned(link.stateNodeId) && link.cellId != NODEID_NONE))
        link.stateKey = LinkKey(link.stateNodeId, link.cellId);
    return link;
}

NtnChannelModel *NtnChannelModel::platformChannelModel(MacNodeId bsId)
{
    checkPlatform(bsId);
    auto *phy = check_and_cast<PhyBase *>(binder_->getPhyByNodeId(bsId));
    return check_and_cast<NtnChannelModel *>(phy->getChannelModel(carrierFrequency_));
}

void NtnChannelModel::checkLinkParameters(const LinkKey& key, NtnChannelModel *ue, NtnChannelModel *platform)
{
    if (checkedLinks_.count(key))
        return;
    // Propagation/state parameters describe one link, whereas antenna gains
    // describe their physical endpoints and may legitimately differ by node.
    for (const char *name : {"satelliteAltitudeThreshold", "ntnScenario", "ntnFrequencyBand", "ntnGeometry",
            "ntnLos", "minElevationAngle", "maxSatelliteSlantDistance", "losElevationDecorrelation",
            "spatialConsistency", "correlationDistance", "useTorus", "interpolateElevationTables", "scintillationLoss",
            "equatorialIonosphericScintillation", "zenithAtmosphericAttenuation", "shadowing",
            "fading", "fadingType", "numFadingPaths", "delayRms", "motionSource", "satelliteDoppler", "ntnPropagationDelay",
            "thermalNoise", "ueNoiseFigure", "bsNoiseFigure", "cableLoss"}) {
        if (ue->par(name).str() != platform->par(name).str())
            throw cRuntimeError("NtnChannelModel: inconsistent '%s' for link [%d,%d] on %g GHz: UE %s, platform %s",
                    name, (int)num(key.a), (int)num(key.b), carrierFrequencyGHz_,
                    ue->par(name).str().c_str(), platform->par(name).str().c_str());
    }
    if (ue->numBands_ != platform->numBands_ || ue->getNumerologyIndex() != platform->getNumerologyIndex())
        throw cRuntimeError("NtnChannelModel: incompatible carrier bandwidth/numerology at the endpoints");
    checkedLinks_.insert(key);
}

void NtnChannelModel::configureAntennaGains(RadioLink& link)
{
    if (!isNtnLink(link))
        return;
    auto *platform = platformChannelModel(resolveBaseStationId(link));
    auto *ue = ueOwner(link.stateNodeId);
    // the platform's antenna, in both directions (reciprocity): its bore-sight
    // gain, and with satelliteBeamwidth the pattern towards the UE
    double satelliteGain = platform->antennaGainSatellite_;
    if (platform->satelliteBeamKa_ > 0)
        satelliteGain += platform->satelliteBeamGain(link);
    const double terminalGain = ue->antennaGainUeSatellite_;
    link.txAntennaGain = link.txIsBaseStation ? satelliteGain : terminalGain;
    link.rxAntennaGain = link.txIsBaseStation ? terminalGain : satelliteGain;
}

double NtnChannelModel::satelliteBeamGain(const RadioLink& link)
{
    Coord ueCoord, bsCoord;
    getEndpoints(link, ueCoord, bsCoord);
    const auto geometry = ntnPathLoss_->computeGeometry(getTwoDimDistance(ueCoord, bsCoord), bsCoord.z - ueCoord.z);
    const double eta = ntnPathLoss_->nadirAngle(geometry);
    const double pattern = Tr38811PathLossModel::satelliteAntennaPattern(eta, satelliteBeamKa_);
    // exactly 0 only at a zero of J1; the smallest positive double keeps the
    // budget finite there (about -3077 dB, no power)
    const double gain = 10.0 * std::log10(std::max(pattern, std::numeric_limits<double>::min()));
    EV << "NtnChannelModel::satelliteBeamGain - nadir angle " << eta << " deg, normalized pattern " << gain << " dB" << endl;
    return gain;
}

simtime_t NtnChannelModel::getPropagationDelay(const RadioLink& link)
{
    if (!ntnPropagationDelay_ || !isNtnLink(link))
        return SIMTIME_ZERO;
    // This UE's first uplink frame can precede the link's first attenuation
    // evaluation. Check the link's parameters now, so that a platform that
    // adds no flight time is reported as an inconsistent link rather than as
    // a missing history reservation. Other peers are left to those checks.
    if (!link.txIsBaseStation && link.txId == phy_->getMacNodeId() && isUeOwned(link.txId)) {
        auto *bsPhy = dynamic_cast<PhyBase *>(binder_->getPhyByNodeId(link.rxId));
        auto *platformModel = bsPhy != nullptr ? dynamic_cast<NtnChannelModel *>(bsPhy->getChannelModel(carrierFrequency_)) : nullptr;
        if (platformModel != nullptr)
            checkLinkParameters(LinkKey(link.txId, link.rxId), this, platformModel);
    }
    Coord ue, platform;
    getEndpoints(link, ue, platform);
    const auto geometry = ntnPathLoss_->computeGeometry(getTwoDimDistance(ue, platform), platform.z - ue.z);
    return SimTime(geometry.slantRange / SPEED_OF_LIGHT);
}

bool NtnChannelModel::mayAddPropagationDelay() const
{
    // NTN classification depends on the base station's height, not on a UE's
    // (possibly infinite) mobility region. A stationary terrestrial platform
    // cannot create a future delayed link.
    if (!ntnPropagationDelay_ || getNodeTypeById(phy_->getMacNodeId()) != NODEB)
        return false;
    if (phy_->getCoord().z > satelliteAltitudeThreshold_)
        return true;
    auto *node = binder_->getNodeModule(phy_->getMacNodeId());
    auto *mobility = node != nullptr ? dynamic_cast<IMobility *>(node->getSubmodule("mobility")) : nullptr;
    if (mobility == nullptr || mobility->getMaxSpeed() == 0)
        return false;
    const double highest = mobility->getConstraintAreaMax().z;
    return !std::isfinite(highest) || highest > satelliteAltitudeThreshold_;
}

bool NtnChannelModel::computeNtnLos(const LinkKey& key, const Coord& ueCoord, double elevation)
{
    auto it = ntnLosState_.find(key);
    if (it == ntnLosState_.end()
            || ueCoord.distance(it->second.position) > correlationDistance_
            || std::fabs(elevation - it->second.elevation) > losElevationDecorrelation_) {
        const bool los = ntnDynamicLos_ ? uniform(0.0, 1.0) <= ntnPathLoss_->losProbability(elevation) : ntnFixedLos_;
        ntnLosState_[key] = {los, ueCoord, elevation};
        return los;
    }
    return it->second.los;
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
    // The parameter, not getTxDirection(): PhyEnb sets that member in
    // INITSTAGE_SIMU5G_PHYSICAL_LAYER, the stage of the initial cell scan of
    // the UEs, which runs first if the UEs precede the platform in the network
    if (bsPhy->par("txDirection").stdstringValue() == "ANISOTROPIC")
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
    // Legacy coordinate-only callers can omit UE identity. Normal initial
    // candidate scans now recover the local UE identity in linkFor().
    // Background UEs have no channel model.
    if (!isUeOwned(ueId) || !checkedUes_.insert(ueId).second)
        return;
    obtainUeChannelModel(ueId);
}

double NtnChannelModel::getAttenuation(const RadioLink& link)
{
    if (isNtnLink(link))
        return getNtnAttenuation(link);

    if (!isLinkCovered(link)) {
        // the position history defines the UE speed, so it is kept current
        updatePositionHistory(link.stateNodeId, link.stateCoord);
        EV << "NtnChannelModel::getAttenuation - terrestrial link of " << link.stateKey << " out of coverage (distance "
           << link.txCoord.distance(link.rxCoord) << " m > terrestrialMaxDistance " << terrestrialMaxDistance_ << " m)" << endl;
        return ATT_OUT_OF_COVERAGE;
    }
    return getTerrestrialAttenuation(link);
}

double NtnChannelModel::getTerrestrialAttenuation(const RadioLink& link)
{
    const MacNodeId bsId = terrestrialBaseStationId(link);
    if (spatialConsistency_ && isUeOwned(link.stateNodeId) && bsId != NODEID_NONE)
        return getSpatialTerrestrialAttenuation(link, bsId);
    NtnChannelModel *owner = (isUeOwned(link.stateNodeId) && bsId != NODEID_NONE)
            ? findUeChannelModel(link.stateNodeId) : nullptr;
    if (owner == nullptr)
        return StochasticChannelModel::getAttenuation(link);

    // The UE's model holds the LOS state, its redraw anchor and the shadowing
    // of the link in its own maps, for every evaluator of the link
    RadioLink owned = link;
    owned.stateKey = LinkKey(link.stateNodeId, bsId);
    owned.useUeSideMaps = false;
    if (owner == this)
        return StochasticChannelModel::getAttenuation(owned);

    checkTerrestrialLinkParameters(owned.stateKey, owner);
    const double attenuation = owner->StochasticChannelModel::getAttenuation(owned);
    // the position history of this model still defines the UE speed here
    updatePositionHistory(link.stateNodeId, link.stateCoord);
    EV << "NtnChannelModel::getAttenuation - terrestrial link " << owned.stateKey
       << " evaluated with the state held by UE " << link.stateNodeId << ": " << attenuation << " dB" << endl;
    return attenuation;
}

MacNodeId NtnChannelModel::terrestrialBaseStationId(const RadioLink& link)
{
    if (link.cellId != NODEID_NONE)
        return link.cellId;
    // cellularLink() with UL: the local module is the base station
    if (!link.txIsBaseStation)
        return phy_->getMacNodeId();
    // cellularLink() with DL: the local module is the UE, and only the position
    // of the base station is known
    return NODEID_NONE;
}

NtnChannelModel *NtnChannelModel::findUeChannelModel(MacNodeId ueId)
{
    if (phy_->getMacNodeId() == ueId)
        return this;
    auto *uePhy = dynamic_cast<PhyBase *>(binder_->getPhyByNodeId(ueId));
    return uePhy != nullptr ? dynamic_cast<NtnChannelModel *>(uePhy->getChannelModel(carrierFrequency_)) : nullptr;
}

void NtnChannelModel::checkTerrestrialLinkParameters(const LinkKey& key, NtnChannelModel *ue)
{
    if (!checkedTerrestrialLinks_.insert(key).second)
        return;
    for (const char *name : {"pathLossType", "scenario", "nodebHeight", "ueHeight", "buildingHeight", "streetWidth",
            "insideBuilding", "useBuildingPenetrationHighLossModel", "tolerateMaxDistViolation", "useTorus",
            "dynamicLos", "fixedLos", "correlationDistance", "shadowing", "motionSource", "spatialConsistency"}) {
        if (ue->par(name).str() != par(name).str())
            throw cRuntimeError("NtnChannelModel: inconsistent '%s' for terrestrial link [%d,%d] on %g GHz: UE %s, "
                                "base station %s. The UE's channel model evaluates the large-scale state of its "
                                "terrestrial links for both ends, so give both the same value",
                                name, (int)num(key.a), (int)num(key.b), carrierFrequencyGHz_,
                                ue->par(name).str().c_str(), par(name).str().c_str());
    }
}

bool NtnChannelModel::isInCoverage(UserControlInfo *lteInfo)
{
    return isLinkCovered(linkFor(lteInfo));
}

bool NtnChannelModel::isLinkCovered(const RadioLink& link)
{
    Coord ueCoord, bsCoord;
    getEndpoints(link, ueCoord, bsCoord);
    if (bsCoord.z > satelliteAltitudeThreshold_) {
        const auto geometry = ntnPathLoss_->computeGeometry(getTwoDimDistance(ueCoord, bsCoord), bsCoord.z - ueCoord.z);
        return Tr38811PathLossModel::isCovered(geometry, minElevationAngle_, maxSatelliteSlantDistance_);
    }
    checkTerrestrialCoverage(link);
    // same test as before the predicate was shared: only a distance beyond the limit is out of coverage
    return terrestrialMaxDistance_ < 0 || !(link.txCoord.distance(link.rxCoord) > terrestrialMaxDistance_);
}

void NtnChannelModel::checkTerrestrialCoverage(const RadioLink& link)
{
    // a link built without identities (cellularLink()) has no base station to compare with
    const MacNodeId bsId = link.txIsBaseStation ? link.txId : link.rxId;
    if (bsId == NODEID_NONE || checkedCells_.count(bsId))
        return;
    auto *bsPhy = dynamic_cast<PhyBase *>(binder_->getPhyByNodeId(bsId));
    // a base station that has not set up its channel models yet is asked again at the next evaluation
    if (bsPhy == nullptr || bsPhy->getChannelModels().empty())
        return;
    checkedCells_.insert(bsId);
    auto *cellModel = dynamic_cast<NtnChannelModel *>(bsPhy->getChannelModel(carrierFrequency_));
    if (cellModel == nullptr || cellModel == this)
        return;
    const double cellLimit = cellModel->par("terrestrialMaxDistance").doubleValue();
    // any negative value disables the limit, so two negative values agree
    if (cellLimit != terrestrialMaxDistance_ && (cellLimit >= 0 || terrestrialMaxDistance_ >= 0))
        throw cRuntimeError("NtnChannelModel: inconsistent 'terrestrialMaxDistance' for base station %d on %g GHz: "
                            "this model %g m, the base station's %g m. The coverage radius belongs to the cell: "
                            "give the UE and the base station the same value (a negative one disables the limit)",
                            static_cast<int>(num(bsId)), carrierFrequencyGHz_, terrestrialMaxDistance_, cellLimit);
}

double NtnChannelModel::getNtnAttenuation(const RadioLink& link)
{
    Coord ueCoord, bsCoord;
    getEndpoints(link, ueCoord, bsCoord);
    const MacNodeId bsId = resolveBaseStationId(link);
    checkPlatform(bsId);
    checkUe(link.stateNodeId);
    const LinkKey key(link.stateNodeId, bsId);
    auto *owner = ueOwner(link.stateNodeId);
    if (isUeOwned(link.stateNodeId))
        checkLinkParameters(key, owner, platformChannelModel(bsId));

    const Tr38811PathLossModel::LinkGeometry geometry =
        ntnPathLoss_->computeGeometry(getTwoDimDistance(ueCoord, bsCoord), bsCoord.z - ueCoord.z);

    if (!Tr38811PathLossModel::isCovered(geometry, minElevationAngle_, maxSatelliteSlantDistance_))
    {
        updatePositionHistory(link.stateNodeId, link.stateCoord);
        EV << "NtnChannelModel::getAttenuation - NTN link " << key << " out of coverage: elevation "
           << geometry.elevation << " deg, slant range " << geometry.slantRange << " m" << endl;
        return ATT_OUT_OF_COVERAGE;
    }

    // spatialConsistency: the state of the UE's square and elevation bin
    const bool spatial = spatialConsistency_ && isUeOwned(link.stateNodeId);
    const int elevationBin = spatial ? static_cast<int>(std::floor(geometry.elevation / losElevationDecorrelation_)) : 0;
    bool los;
    if (spatial)
        los = ntnDynamicLos_
                ? spatialUniform(SPATIAL_NTN_LOS, bsId, ueCoord, elevationBin) <= ntnPathLoss_->losProbability(geometry.elevation)
                : ntnFixedLos_;
    else
        los = owner->computeNtnLos(key, ueCoord, geometry.elevation);

    // FSPL + CL + PL_g + PL_s
    const double pathLoss = ntnPathLoss_->pathLoss(geometry, los);
    double attenuation = pathLoss;

    // shadow fading (not applied to background UEs, as for terrestrial links;
    // a link without a UE identity keeps its deviate here, see ueOwner())
    double shadowing = 0.0;
    if (num(link.stateNodeId) < BGUE_MIN_ID && shadowing_) {
        const double sigma = ntnPathLoss_->shadowingStdDev(geometry.elevation, los);
        shadowing = sigma * (spatial
                ? spatialNormal(SPATIAL_NTN_SHADOWING, bsId, ueCoord, elevationBin)
                : computeNtnShadowingDeviate(key, link.stateNodeId,
                        getNodeTravelledDistance(link.stateNodeId), link.useUeSideMaps));
        attenuation += shadowing;
    }

    updatePositionHistory(link.stateNodeId, link.stateCoord);
    updateCorrelationDistance(key, link.stateCoord);

    EV << "NtnChannelModel::getAttenuation - NTN link " << key << ": elevation " << geometry.elevation
       << " deg, slant range " << geometry.slantRange << " m, " << (los ? "LOS" : "NLOS")
       << ", FSPL+CL+PLg+PLs " << pathLoss << " dB, SF " << shadowing
       << " dB -> propagation attenuation " << attenuation << " dB" << endl;

    return attenuation;
}

double NtnChannelModel::computeNtnShadowingDeviate(const LinkKey& key, MacNodeId ueId, double travelledDistance, bool)
{
    // Large-scale NTN shadowing belongs to the physical endpoint pair, also
    // when the link is evaluated as interference or in the opposite direction.
    auto *owner = ueOwner(ueId);
    ShadowFadingMap *deviates = &owner->ntnShadowing_;

    auto it = deviates->find(key);
    if (it == deviates->end()) {
        const double z = owner->normal(0.0, 1.0);
        (*deviates)[key] = std::make_pair(NOW, z);
        owner->ntnShadowingDistance_[key] = travelledDistance;
        return z;
    }

    // Preserve the exponential update rule, but use the path actually
    // reported since this link's last draw. Starting after a long stop must
    // not retroactively apply the new speed to the stationary interval.
    const double space = travelledDistance - owner->ntnShadowingDistance_.at(key);
    if (space > correlationDistance_) {
        const double a = exp(-0.5 * (space / correlationDistance_));
        const double z = a * it->second.second + sqrt(1 - pow(a, 2)) * owner->normal(0.0, 1.0);
        it->second = std::make_pair(NOW, z);
        owner->ntnShadowingDistance_[key] = travelledDistance;
        return z;
    }
    return it->second.second;
}

NtnChannelModel *NtnChannelModel::obtainUeChannelModel(MacNodeId ueId)
{
    // Initial candidate selection precedes the UE's registration in the
    // Binder UE list, but this carrier's evaluating UE model already exists.
    if (phy_->getMacNodeId() == ueId)
        return this;
    auto *uePhy = dynamic_cast<PhyBase *>(binder_->getPhyByNodeId(ueId));
    if (uePhy == nullptr)
        throw cRuntimeError("NtnChannelModel: UE %d not found", static_cast<int>(num(ueId)));

    auto *ueChannelModel = dynamic_cast<NtnChannelModel *>(uePhy->getChannelModel(carrierFrequency_));
    if (ueChannelModel == nullptr)
        throw cRuntimeError("NtnChannelModel: the channel model of UE %d on the %g GHz carrier is not an NtnChannelModel; "
                            "both ends of an NTN link must use NtnChannelModel", static_cast<int>(num(ueId)), carrierFrequencyGHz_);
    return ueChannelModel;
}

bool NtnChannelModel::isUeOwned(MacNodeId ueId)
{
    return ueId != NODEID_NONE && num(ueId) < BGUE_MIN_ID;
}

NtnChannelModel *NtnChannelModel::ueOwner(MacNodeId ueId)
{
    return isUeOwned(ueId) ? obtainUeChannelModel(ueId) : this;
}

NtnChannelModel::ShadowFadingMap *NtnChannelModel::obtainUeNtnShadowingMap(MacNodeId ueId)
{
    return &obtainUeChannelModel(ueId)->ntnShadowing_;
}

double NtnChannelModel::computeFadingSpeed(const RadioLink& link, double ueSpeed)
{
    if (!isNtnLink(link))
        return ueSpeed;

    // A compensated satellite shift does not broaden the fading spectrum.
    // Use the reported UE velocity for this NTN-only path; finite-difference
    // playground history can otherwise alternate between zero and spikes.
    if (!satelliteDoppler_)
        return getNodeVelocity(link.stateNodeId).length();

    Coord ueCoord, bsCoord;
    getEndpoints(link, ueCoord, bsCoord);
    const double speed = radialSpeed(ueCoord, bsCoord,
            getNodeVelocity(link.stateNodeId), getNodeVelocity(resolveBaseStationId(link)), *ntnPathLoss_);
    EV << "NtnChannelModel::computeFadingSpeed - " << link.stateKey << ": UE speed " << ueSpeed
       << " m/s, relative radial speed " << speed << " m/s" << endl;
    return speed;
}

bool NtnChannelModel::computeJakesPhase(const RadioLink& link, double frequency, Coord& phase)
{
    // With a compensated satellite shift, the Jakes spectrum of the UE motion
    // (TR 38.811 v15.4.0 section 6.7.1): the base class's phase of the
    // displacement of the UE
    if (!isNtnLink(link) || (reportedMotion_ && !satelliteDoppler_))
        return StochasticChannelModel::computeJakesPhase(link, frequency, phase);

    // The paper's relative radial speed (satelliteDoppler), or, with
    // motionSource "positionHistory", the reported UE speed, as the maximum
    // Doppler frequency of every path: its integral over the evaluation times,
    // one history for DL CQI and reception (both use the UE's Jakes map)
    auto *owner = link.useUeSideMaps ? obtainUeChannelModel(link.stateNodeId) : this;
    phase = Coord(owner->ntnDopplerPhase_[link.stateKey].advance(simTime().dbl(), frequency), 0, 0);
    return true;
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

double NtnChannelModel::spatialUniform(int stream, MacNodeId bsId, const Coord& ueCoord, int elevationBin) const
{
    const int64_t ix = static_cast<int64_t>(std::floor(ueCoord.x / correlationDistance_));
    const int64_t iy = static_cast<int64_t>(std::floor(ueCoord.y / correlationDistance_));
    uint64_t h = mix64(spatialSeed_);
    h = mix64(h ^ static_cast<uint64_t>(stream));
    h = mix64(h ^ static_cast<uint64_t>(num(bsId)));
    h = mix64(h ^ static_cast<uint64_t>(ix));
    h = mix64(h ^ static_cast<uint64_t>(iy));
    h = mix64(h ^ static_cast<uint64_t>(static_cast<int64_t>(elevationBin)));
    // the top 53 bits, centred in their interval: strictly inside (0, 1)
    return (static_cast<double>(h >> 11) + 0.5) / 9007199254740992.0;
}

double NtnChannelModel::spatialNormal(int stream, MacNodeId bsId, const Coord& ueCoord, int elevationBin) const
{
    const double u1 = spatialUniform(stream, bsId, ueCoord, elevationBin);
    const double u2 = spatialUniform(stream + SPATIAL_SECOND_UNIFORM, bsId, ueCoord, elevationBin);
    return std::sqrt(-2.0 * std::log(u1)) * std::cos(2.0 * M_PI * u2);
}

double NtnChannelModel::getSpatialTerrestrialAttenuation(const RadioLink& link, MacNodeId bsId)
{
    checkSpatialConsistency(link.stateNodeId);
    const double d3D = link.txCoord.distance(link.rxCoord);
    const double d2D = getTwoDimDistance(link.txCoord, link.rxCoord);
    const bool los = dynamicLos_
            ? spatialUniform(SPATIAL_TN_LOS, bsId, link.stateCoord, 0) <= pathLoss_->computeLosProbability(d3D, d2D)
            : fixedLos_;
    double attenuation = computePathLoss(d3D, d2D, los);
    double shadowing = 0.0;
    if (shadowing_) {
        shadowing = pathLoss_->getShadowingStdDev(d3D, d2D, los) * spatialNormal(SPATIAL_TN_SHADOWING, bsId, link.stateCoord, 0);
        attenuation += shadowing;
    }
    // the position history defines the UE speed, so it is kept current
    updatePositionHistory(link.stateNodeId, link.stateCoord);
    EV << "NtnChannelModel::getAttenuation - terrestrial link [" << num(link.stateNodeId) << "," << num(bsId)
       << "] with the spatially consistent state of its square: " << (los ? "LOS" : "NLOS") << ", SF " << shadowing
       << " dB -> attenuation " << attenuation << " dB" << endl;
    return attenuation;
}

void NtnChannelModel::checkSpatialConsistency(MacNodeId ueId)
{
    if (!spatialCheckedUes_.insert(ueId).second)
        return;
    NtnChannelModel *ue = findUeChannelModel(ueId);
    if (ue != nullptr && ue->spatialConsistency_ != spatialConsistency_)
        throw cRuntimeError("NtnChannelModel: inconsistent 'spatialConsistency' for UE %d on %g GHz: give the UE "
                            "and the base stations the same value", static_cast<int>(num(ueId)), carrierFrequencyGHz_);
}

} //namespace
