//
//                  Simu5G
//
// Authors: Giovanni Nardini, Giovanni Stea, Antonio Virdis (University of Pisa)
//
// This file is part of a software released under the license included in file
// "license.pdf". Please read LICENSE and README files before using it.
// The above files and the present reference are part of the software itself,
// and cannot be removed from it.
//

#ifndef _CONNECTIONCONTROLUE_H_
#define _CONNECTIONCONTROLUE_H_

#include <optional>
#include <utility>
#include <vector>

#include <inet/common/ModuleRefByPar.h>
#include "simu5g/common/LteDefs.h"
#include "simu5g/common/LteTypes.h"
#include "simu5g/stack/rrc/ConnectionControlBase.h"
#include "simu5g/stack/rrc/HandoverMeasurements.h"

namespace simu5g {

using namespace omnetpp;

class Binder;
class PhyUe;
class LteMacUe;
class LteAmc;
class LteAirFrame;
class UserControlInfo;
class BearerManagement;
class ConnectionControlEnb;
class HandoverPacketHolderUe;
class LteDlFeedbackGenerator;

class ConnectionControlUe : public ConnectionControlBase
{
  protected:
    PhyUe *phy_;

    MacNodeId nodeId_ = NODEID_NONE;
    bool isNr_ = false;

    // The type of the session the UE requests (the sessionType parameter)
    SessionType sessionType_ = IP_V4;

    /** The current serving node */
    MacNodeId servingNodeId_ = NODEID_NONE;

    /** Latest filtered beacon SINR of the serving cell (legacy Rssi name). */
    double servingNodeRssi_ = -999.0;

    /** Selected target, current cell when staying attached, or NONE to detach. */
    MacNodeId candidateServingNodeId_ = NODEID_NONE;

    /** Measurement belonging to candidateServingNodeId_, never another cell. */
    double candidateServingNodeRssi_ = -999.0;

    HandoverMeasurements handoverMeasurements_;
    bool forcedDetachment_ = false;

    /**
     * Deferred decision/DC coordination interval, separate from time-to-trigger
     * (the handoverDelta parameter). It batches the beacons of one round; with
     * flight time it must exceed the largest one-way delay of a beacon.
     */
    double handoverDelta_ = 0.00001;

    // Time for completion of the handover procedure
    double handoverLatency_;
    double handoverDetachmentTime_;
    double handoverAttachmentTime_;

    // Lower threshold of RSSI for detachment
    double minRssi_;

    bool hasCollector = false;

    /** Statistic for serving cell */
    static simsignal_t servingCellSignal_;
    /** Handover procedure events (observation only): measurement report, execution start */
    static simsignal_t handoverReportSignal_;
    static simsignal_t handoverStartSignal_;

    /** Self message to trigger handover procedure evaluation */
    cMessage *handoverStarter_ = nullptr;

    /** Measurement expiry and per-neighbour event time-to-trigger deadlines. */
    cMessage *handoverEvaluation_ = nullptr;

    // This leg's handover in the making, as (serving node, candidate) when a beacon
    // triggered it, until the leg has handed over or the handover was given up; the
    // other leg of a dual-stack UE coordinates its own handover with it
    std::optional<std::pair<MacNodeId, MacNodeId>> triggeredHandover_;

    /** Self message to start the handover procedure */
    cMessage *handoverTrigger_ = nullptr;

    // Group handover (the handoverLeader parameter). The leader of a group has its
    // followers; a follower has its leader and takes no decision of its own.
    ConnectionControlUe *groupLeader_ = nullptr;
    std::vector<ConnectionControlUe *> groupFollowers_;
    // Zero-delay message through which the leader's followers start the leader's step
    // after the event that started it, and that step: (leaving cell, target cell)
    cMessage *groupSync_ = nullptr;
    std::optional<std::pair<MacNodeId, MacNodeId>> groupStep_;

    /**
     * Handover switch
     */
    bool enableHandover_;

    inet::ModuleRefByPar<Binder> binder_;
    inet::ModuleRefByPar<LteMacUe> mac_;
    BearerManagement *bearerManagement_ = nullptr;
    inet::ModuleRefByPar<HandoverPacketHolderUe> handoverPacketHolder_;
    inet::ModuleRefByPar<LteDlFeedbackGenerator> fbGen_;
    inet::ModuleRefByPar<ConnectionControlUe> otherConnectionControl_;

  protected:
    int numInitStages() const override { return inet::NUM_INIT_STAGES; }
    void initialize(int stage) override;
    void finish() override;
    void handleMessage(cMessage *msg) override;

    // The handoverStarter timer fired: the DC leg coordination, then a handover is
    // reported to the serving base station (measurementReport), which commands it
    // (handoverCommand()); an attachment from nowhere or a detachment starts here
    virtual void triggerHandover();
    // Start the handover, attachment or detachment: the ledger moves ahead, the uplink
    // is held, the handoverTrigger timer runs the execution (doHandover())
    virtual void startHandover();
    virtual void doHandover();
    /**
     * Tear down this UE's own side of the bearer state it shares with @p servingNodeId:
     * its MAC queues and RLC/PDCP entities toward that node (the node releases its own
     * side when told, see ConnectionControlEnb::ueContextRelease()/connectionLost()).
     *
     * @param localNodeIsBeingDeleted  true when the whole UE module tree is being deleted
     *        mid-simulation (see finish()). The local RLC/PDCP entity modules are then left
     *        alone: they are submodules of the NIC that is about to be destroyed anyway, and
     *        deleting them here would mutate the submodule list that OMNeT++'s callFinish()
     *        is enumerating, which aborts the run with "SubmoduleIterator: Submodule
     *        insertion/deletion detected".
     */
    virtual void deleteOwnBuffers(MacNodeId servingNodeId, bool localNodeIsBeingDeleted = false);
    void evaluateHandover(bool scheduleStart = true);
    bool canMeasureCell(MacNodeId cell) const;

    // The control-plane entry point of a base station, through the Binder's node
    // directory; throws if there is none (the UE is attached nowhere)
    virtual ConnectionControlEnb *baseStationControl(MacNodeId bsId);
    // The base station that establishes a flow's bearers: the one the flow names as
    // its infrastructure end, else (a sidelink flow) the serving node of the source
    virtual ConnectionControlEnb *baseStationFor(const FlowId& flow);

    /// True if this UE is a dual-stack one, i.e. it has a second stack ("leg") whose
    /// connection control this one must coordinate with in DC scenarios.
    bool hasOtherLeg() const { return otherConnectionControl_ != nullptr; }

    // What this leg reports of itself when it connects to a base station
    virtual UeCapabilities getCapabilities() const { return UeCapabilities(); }

  public:
    ~ConnectionControlUe() override;

    void setPhy(PhyUe *phy) {phy_ = phy;}
    PhyUe *getPhy() const {return phy_;}

    MacNodeId getNodeId() const { return nodeId_; }
    MacNodeId getServingNodeId() const { return servingNodeId_; }
    // This leg's handover in the making (see triggeredHandover_), or nullptr
    const std::pair<MacNodeId, MacNodeId> *getTriggeredHandover() const { return triggeredHandover_ ? &*triggeredHandover_ : nullptr; }

    /**
     * Called from PHY on reception of a beacon signal
     */
    virtual void beaconReceived(LteAirFrame *frame, UserControlInfo *lteInfo);

    /**
     * Used in a DC setup. Called by a ConnectionControlUe to force the
     * other one to do the handover.
     */
    virtual void forceHandover();

    bool isGroupFollower() const { return groupLeader_ != nullptr; }

    // Group handover, from the leader: start the leader's step -- leaving @p leaderSource
    // (NODEID_NONE: attaching), for @p target (NODEID_NONE: detaching) -- now. The UE
    // must be served by @p leaderSource, as the leader is.
    virtual void followGroupHandover(MacNodeId leaderSource, MacNodeId target);

    // RRCReconfiguration with sync, from the serving base station: this leg hands over
    // to the given cell (the base station's answer to the leg's measurementReport)
    virtual void handoverCommand(MacNodeId targetNodeId);

    // The radio link to this leg failed, as the serving base station's RLC detected
    // it (the RRC release, as far as the model needs it): the UE releases its end of
    // the link
    virtual void radioLinkFailure(MacNodeId bsId);

    // The UE's control-plane entry point (ConnectionControlBase): the node's data
    // path asks for bearers here, and this leg's serving base station -- which is
    // where they are established -- is asked in turn
    DrbId establishBearer(const FlowId& flow, SessionId session, const FlowBindingKey& key, const inet::Packet *pkt) override;
    DrbId establishBearer(const FlowId& flow, const BearerRequest& req) override;
    DrbId resolveDrbForQfi(MacNodeId ueNodeId, SessionId session, Qfi qfi) override;
    // An infrastructure bearer's identity is its base station's to release; nothing
    // to do here (the D2D subclass returns a sidelink bearer's to the sidelink pool)
    void bearerReleased(DrbKey bearer) override;
    void multicastGroupJoined(MacNodeId nodeId, MacNodeId groupId) override;
    // The UE's RLC detected the failure of a leg's link to its serving base station:
    // the base station is told (ConnectionControlEnb::radioLinkFailure())
    void radioLinkFailure(MacNodeId localId, MacNodeId peerId) override;
    // Bearer installation, from the serving base station: each forwards to the UE's
    // BearerManagement. A bearer of a session whose payload the UE's NIC cannot carry
    // (see DrbDesc::sessionType) is an error.
    void configureDrb(const DrbDesc& drb) override;
    void createIncomingConnection(const FlowId& flow, const BearerRequest& req, bool withPdcp) override;
    void createOutgoingConnection(const FlowId& flow, const BearerRequest& req, bool withPdcp) override;
    void setUplinkQfiRules(QfiRuleSet&& rules) override;
};

} //namespace

#endif /* _CONNECTIONCONTROLUE_H_ */
