//
//                  Simu5G
//
// Copyright (C) 2019-2021 Giovanni Nardini, Giovanni Stea, Antonio Virdis et al. (University of Pisa)
// Copyright (C) 2022-2026 Giovanni Nardini, Giovanni Stea et al. (University of Pisa)
//
// This file is part of a software released under the license included in file
// "license.pdf". Please read LICENSE and README files before using it.
// The above files and the present reference are part of the software itself,
// and cannot be removed from it.
//

#ifndef _NRMACUE_H_
#define _NRMACUE_H_

#include "simu5g/stack/mac/LteMacUe.h"

namespace simu5g {

class NrMacUe : public LteMacUe
{
  public:
    NrMacUe();

  protected:
    // UE-local slot timing (NED parameters slotAlignment, slotAlignmentGuard):
    // with service-link flight time d, the UE's slot boundaries follow the
    // downlink as received, i.e. the serving cell's slot grid shifted by
    // d + guard, instead of the gNB grid itself
    bool slotAlignment_ = false;
    simtime_t slotAlignmentGuard_;
    simtime_t slotOffset_;              // shift in effect for the next tick
    MacNodeId alignedCell_ = NODEID_NONE; // cell the shift was computed for
    simtime_t lastTick_;
    simtime_t lastResync_ = -1.0;       // tick at which the shift last jumped (attach, handover)
    // frames of the aligned cell received while a shift is in effect, those
    // that came just after the slot boundary instead of before it, smallest lead
    long alignedArrivals_ = 0;
    long lateArrivals_ = 0;
    simtime_t minArrivalLead_ = SIMTIME_MAX;
    // largest flight time seen, and whether the H-ARQ advice has been given
    simtime_t maxFlightTime_;
    bool harqAdviceGiven_ = false;

    void initialize(int stage) override;
    void handleMessage(cMessage *msg) override;
    void finish() override;

    /// Service-link flight time from the serving cell, zero when unattached.
    simtime_t servingFlightTime();

    /// Called after each tick: moves the next tick to the serving cell's
    /// received slot boundary plus the guard.
    void alignSlotTiming();

    /// Accounts a frame from the PHY against the slot boundary that should take it.
    void checkArrivalTiming(cMessage *msg);

    /**
     * Main loop
     */
    void handleSelfMessage() override;

    /// NR carriers are served on their own numerology period
    bool isCarrierActive(GHz carrierFrequency) override
    {
        return getNumerologyPeriodCounter(binder_->getNumerologyIndexFromCarrierFreq(carrierFrequency)) == 0;
    }

    /// asynchronous H-ARQ: pick an empty unit within the first available process
    UnitList reserveTxHarqUnits(LteHarqBufferTx *txBuf, Direction dir) override;

    /**
     * macPduMake() creates MAC PDUs (one for each CID)
     * by extracting SDUs from Real Mac Buffers according
     * to the Schedule List.
     * It sends them to H-ARQ (at the moment lower layer)
     *
     * On UE it also adds a BSR control element to the MAC PDU
     * containing the size of its buffer (for that CID)
     */
    /// NR bearers are peer-addressed: the destination comes from the flow, not the cell.
    MacNodeId pduDestId(MacCid destCid) override { return connDescOut_.at(destCid).flowInfo.getDestId(); }

    /// An entry with no SDUs is only worth a PDU if it can carry a pending BSR.
    bool shouldSkipScheduleEntry(unsigned int sduPerCid) const override { return sduPerCid == 0 && !isBsrPending(); }

    inet::Packet *createUlMacPdu(MacCid destCid, GHz carrierFreq, MacNodeId destId) override;
};

} //namespace

#endif
