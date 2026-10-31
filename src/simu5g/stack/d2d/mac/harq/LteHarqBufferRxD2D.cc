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

#include "simu5g/stack/d2d/mac/harq/LteHarqBufferRxD2D.h"
#include "simu5g/stack/mac/packet/LteMacPdu.h"
#include "simu5g/common/LteControlInfo.h"
#include "simu5g/stack/mac/packet/LteHarqFeedback_m.h"
#include "simu5g/stack/mac/LteMacBase.h"
#include "simu5g/stack/mac/LteMacEnb.h"

namespace simu5g {

using namespace omnetpp;

LteHarqBufferRxD2D::LteHarqBufferRxD2D(unsigned int num, LteMacBase *owner, Binder *binder, MacNodeId srcId, bool isMulticast)
    : LteHarqBufferRx(binder, owner, num, srcId)
{
    // interned at runtime -- see the "Signals" note in D2dUeMacBase.h
    macThroughputD2D_ = cComponent::registerSignal("macThroughputD2D");
    macDelayD2D_ = cComponent::registerSignal("macDelayD2D");

    initMacUe();
    isMulticast_ = isMulticast;

    for (unsigned int i = 0; i < numHarqProcesses_; i++) {
        processes_[i] = new LteHarqProcessRxD2D(i, macOwner_, binder);
    }

    // direction the received data travels in, used to pick the DL/UL statistics
    dir = (macOwner_->getNodeType() == NODEB) ? UL : DL;
}

void LteHarqBufferRxD2D::insertPdu(Codeword cw, Packet *pkt)
{
    auto pdu = pkt->peekAtFront<LteMacPdu>();
    auto uInfo = pkt->getTag<UserControlInfo>();

    MacNodeId srcId = uInfo->getSourceId();
    if (macOwner_->isHarqReset(srcId)) {
        // if the HARQ processes have been aborted during this TTI (e.g. due to a D2D mode switch),
        // incoming packets should not be accepted
        delete pkt;
        return;
    }

    unsigned char acid = uInfo->getAcid();
    if (acid >= numHarqProcesses_)
        throw cRuntimeError("H-ARQ RX: PDU from node %d uses process %d, but %s has only %d processes; "
                "both ends of a link must use the same harqProcesses",
                num(srcId), (int)acid, macOwner_->getFullPath().c_str(), numHarqProcesses_);
    processes_[acid]->insertPdu(cw, pkt);
    // debug output
    EV << "H-ARQ RX: new PDU (id " << pdu->getId() << " ) inserted into process " << (int)acid << endl;
}

void LteHarqBufferRxD2D::sendFeedback()
{
    for (unsigned int i = 0; i < numHarqProcesses_; i++) {
        for (Codeword cw = 0; cw < MAX_CODEWORDS; ++cw) {
            if (processes_[i]->isEvaluated(cw)) {
                // create a copy of the feedback to be sent to the eNB
                auto pkt = check_and_cast<LteHarqProcessRxD2D *>(processes_[i])->createFeedbackMirror(cw);
                if (pkt == nullptr) {
                    EV << NOW << "LteHarqBufferRxD2D::sendFeedback - cw " << cw << " of process " << i
                       << " contains a PDU belonging to a multicast/broadcast connection. Don't send feedback mirror." << endl;
                }
                else {
                    macOwner_->sendLowerPackets(pkt);
                }

                auto pktHbf = (processes_[i])->createFeedback(cw);

                if (pktHbf == nullptr) {
                    EV << NOW << "LteHarqBufferRxD2D::sendFeedback - cw " << cw << " of process " << i
                       << " contains a PDU belonging to a multicast/broadcast connection. Don't send feedback." << endl;
                    continue;
                }

                auto hfb = pktHbf->peekAtFront<LteHarqFeedback>();
                // debug output:
                auto cInfo = pktHbf->getTag<UserControlInfo>();
                const char *r = hfb->getResult() ? "ACK" : "NACK";
                EV << "H-ARQ RX: feedback sent to TX process "
                   << (int)hfb->getAcid() << " Codeword  " << (int)cw
                   << " of node with id "
                   << cInfo->getDestId()
                   << " result: " << r << endl;

                macOwner_->sendLowerPackets(pktHbf);
            }
        }
    }
}

std::list<Packet *> LteHarqBufferRxD2D::extractCorrectPdus()
{
    this->sendFeedback();
    std::list<Packet *> ret;
    unsigned char acid = 0;
    for (unsigned int i = 0; i < numHarqProcesses_; i++) {
        for (Codeword cw = 0; cw < MAX_CODEWORDS; ++cw) {
            if (processes_[i]->isCorrect(cw)) {
                auto temp = processes_[i]->extractPdu(cw);
                unsigned int size = temp->getByteLength();
                auto info = temp->getTag<UserControlInfo>();

                // emit delay statistic
                if (info->getDirection() == D2D)
                    macUe_emit(macDelayD2D_, (NOW - temp->getCreationTime()).dbl());
                else
                    macUe_emit(macDelaySignal_[dir], (NOW - temp->getCreationTime()).dbl()); // TODO `info->getDirection()` and `dir` maybe differs

                // Calculate Throughput by sending the number of bits for this packet
                totalRcvdBytes_ += size;

                double den = (NOW - getSimulation()->getWarmupPeriod()).dbl();

                // emit throughput statistics
                if (den > 0) {
                    double tputSample = (double)totalRcvdBytes_ / den;
                    if (info->getDirection() == D2D)
                        macUe_emit(macThroughputD2D_, tputSample);
                    else
                        macUe_emit(macThroughputSignal_[dir], tputSample); // TODO `info->getDirection()` and `dir` maybe differs
                }

                ret.push_back(temp);
                acid = i;

                EV << "LteHarqBufferRxD2D::extractCorrectPdus H-ARQ RX: PDU (id " << ret.back()->getId()
                   << " ) extracted from process " << (int)acid
                   << " to be sent upper" << endl;
            }
        }
    }

    return ret;
}


} //namespace
