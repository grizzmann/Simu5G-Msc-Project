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

#ifndef _PHYENB_H_
#define _PHYENB_H_

#include "simu5g/stack/phy/PhyBase.h"
#include "simu5g/stack/phy/packet/LteFeedbackPkt.h"

namespace simu5g {

using namespace omnetpp;

class LteFeedbackPkt;

class PhyEnb : public PhyBase
{

  protected:
    /** Broadcast message interval (equal to updatePos interval for mobility) */
    double beaconInterval_;

    /** Self-message to trigger broadcast message sending for handover purposes */
    cMessage *beaconStarter_ = nullptr;

    int randomChannelIndex_;

    void initialize(int stage) override;

    void handleSelfMessage(cMessage *msg) override;
    void handleAirFrame(cMessage *msg) override;
    virtual bool handleControlPkt(UserControlInfo *lteinfo, LteAirFrame *frame);
    virtual void handleFeedbackPkt(UserControlInfo *lteinfo, LteAirFrame *frame);
    virtual void requestFeedback(UserControlInfo *lteinfo, LteAirFrame *frame, inet::Packet *pkt);

    /// appends additional per-link feedback to the feedback packet (default:
    /// none); called after the UL and DL vectors have been stored, with the
    /// control info still in its end-of-loop (DL) state
    virtual void appendExtraFeedback(inet::Ptr<LteFeedbackPkt>& header, UserControlInfo *lteinfo, LteAirFrame *frame, ChannelModelBase *channelModel) {}
    // Feedback computation for PisaPhy
    virtual LteFeedbackComputation *getFeedbackComputationFromName(std::string name, ParameterMap& params);
    virtual void initializeFeedbackComputation();
    virtual LteAirFrame *createBeaconMessage();
    /// Creates a separate beacon for an additional configured carrier using
    /// the same virtual factory as the primary-carrier beacon.
    LteAirFrame *createBeaconMessage(GHz carrierFrequency);

    virtual void emitDistanceFromMaster() {}

  public:
    ~PhyEnb() override;

};

} //namespace

#endif /* _PHYENB_H_ */
