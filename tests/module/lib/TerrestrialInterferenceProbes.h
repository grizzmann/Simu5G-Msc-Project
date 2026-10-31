// Test-only observation of the real PHY transmit/receive paths. No decisions
// or state under test are replaced. The per-case namespace allows every
// regression to be selected independently by opp_test.
#ifndef TERRESTRIAL_INTERFERENCE_PROBES_H
#define TERRESTRIAL_INTERFERENCE_PROBES_H
#include <iostream>
#include "simu5g/stack/phy/PhyEnb.h"
#include "simu5g/stack/phy/PhyUe.h"
#include "simu5g/stack/phy/packet/LteAirFrame.h"
namespace TERRESTRIAL_PROBE_NAMESPACE {
using namespace omnetpp;
using namespace simu5g;
inline void observe(const char *kind, const LteAirFrame *frame, const UserControlInfo& info)
{
    if (info.getFrameType() != DATAPKT) return;
    std::cout << "TER_FRAME " << kind << " " << simTime().raw() << " "
              << frame->getDuration().raw() << " " << info.getSourceId() << " "
              << info.getDestId() << " " << dirToA(info.getDirection()) << " "
              << info.getCarrierFrequency().get() << " bands";
    for (const auto& [antenna, bands] : info.getGrantedBlocks()) {
        if (antenna != MACRO) continue;
        for (const auto& [band, blocks] : bands)
            if (blocks > 0) std::cout << " " << band;
    }
    std::cout << std::endl;
}
template<class Base> class ProbePhy : public Base
{
  protected:
    void initialize(int stage) override
    {
        Base::initialize(stage);
        if (stage == inet::INITSTAGE_LAST) {
            if (!this->binder_->keepsInterferenceHistory() ||
                    this->binder_->getInterferenceHistoryHorizon() != SimTime(3*TTI))
                throw cRuntimeError("Terrestrial mixed-numerology history must have a finite 3ms horizon");
        }
    }
    void sendUnicast(LteAirFrame *frame) override
    {
        observe("TX", frame, *check_and_cast<UserControlInfo *>(frame->getControlInfo()));
        Base::sendUnicast(frame);
    }
    void handleAirFrame(cMessage *message) override
    {
        auto *frame = check_and_cast<LteAirFrame *>(message);
        observe("RX", frame, frame->getAdditionalInfo());
        Base::handleAirFrame(message);
    }
};
class TerProbeEnb : public ProbePhy<PhyEnb> {};
class TerProbeUe : public ProbePhy<PhyUe> {};
Define_Module(TerProbeEnb);
Define_Module(TerProbeUe);
}
#endif
