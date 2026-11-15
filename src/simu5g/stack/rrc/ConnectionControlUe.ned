//
//                  Simu5G
//
// Authors: Andras Varga (OpenSim Ltd)
//
// This file is part of a software released under the license included in file
// "license.pdf". Please read LICENSE and README files before using it.
// The above files and the present reference are part of the software itself,
// and cannot be removed from it.
//

package simu5g.stack.rrc;

//
// UE-side component that manages handover decisions and procedures.
// Receives band-averaged SINR measurements from PHY beacons. Uses an
// A3-inspired event policy; this is not a reference-signal measurement model.
//
simple ConnectionControlUe like IConnectionControl
{
    parameters:
        @display("i=block/control");
        @class(ConnectionControlUe);

        // Whether the UE attaches at initialization to the base station of its
        // technology and carrier with the strongest signal, rather than to the
        // configured serving node. A base station whose coverage does not contain
        // the UE (a channel model with a coverage limit, see NtnChannelModel) is not
        // a candidate; if there are only such base stations the UE starts unattached
        // and attaches by a beacon when it enters a coverage. Without enableHandover
        // beacons are ignored, so such a UE stays unattached for the whole run.
        bool dynamicCellAssociation = default(false);

        // Allows handovers in the UE
        bool enableHandover = default(false);

        // Whether this instance is associated with the NR or the LTE stack
        bool isNr;

        // MacNodeId of the stack leg this controller belongs to (set by the NIC)
        int macNodeId;

        string sessionType;  // The type of the session the UE requests at connection setup (see ~LteUe), set by the NIC

        // Handover duration
        double handoverLatency @unit(s) = default(50ms);
        double handoverDetachmentTime @unit(s) = default(handoverLatency > 0s ? handoverLatency/2 : 25ms);
        double handoverAttachmentTime @unit(s) = default(handoverLatency > 0s ? handoverLatency-handoverDetachmentTime : handoverDetachmentTime);

        // Time from the beacon that triggers a handover decision to its
        // execution, when the decision is evaluated again with the latest
        // measurements. All cells send their beacons at the same instants, so it
        // only has to gather the beacons of one round: the default (10 us)
        // assumes they arrive together. With propagation delay (NTN links,
        // about 2 ms from 600 km overhead, more at low elevation) it must exceed
        // the largest one-way delay, or a fresh terrestrial measurement is
        // compared with a satellite one from the previous round.
        double handoverDelta @unit(s) = default(10us);

        // Whether minRssi is taken from PhyPisaData instead of the minRssi parameter
        bool minRssiDefault = default(true);

        // Configurable minimum threshold RSSI for attaching to an eNB (meaningful only if minRssiDefault==false)
        double minRssi @unit("dB") = default(-99.0dB);

        // Explicit dB hysteresis (0..15 dB, 0.5-dB steps); independent of signal sign.
        double handoverHysteresis @unit("dB") = default(hysteresisFactor == 0 ? 0dB : 1dB);
        // Intentional signed event bias, separate from hysteresis (-15..15 dB).
        double handoverA3Offset @unit("dB") = default(0dB);
        // Entry/leave persistence, separate from the modeled execution latency.
        double handoverTimeToTrigger @unit(s) = default(0s);
        // Samples expire on reception time; must exceed beacon spacing plus delay variation.
        double handoverMeasurementMaxAge @unit(s) = default(2s);
        // TS 38.331 L3 coefficient k (0 disables smoothing), adapted to actual sampling.
        int handoverFilterCoefficient = default(0);
        // Deprecated: only 0 (zero margin) or -1 (unused) is accepted. Nonzero
        // factors have no unambiguous fixed-dB equivalent; configure hysteresis.
        double hysteresisFactor = default(-1);

        string binderModule = default("binder");
        string macModule = default("^.^.mac");
        string bearerManagementModule = default("^.bearerManagement");
        string handoverPacketHolderModule = default("^.^.handoverPacketHolder");
        string feedbackGeneratorModule = default("^.^.dlFbGen"); // TODO or "^.^.nrDlFbGen"
        string otherConnectionControlModule = default("");

        // Group handover. A UE with a non-empty handoverLeader (the path of another
        // UE's ConnectionControlUe from the network, e.g.
        // ".ueEmbb[18].cellularNic.rrc.nrConnectionControl") takes no handover decision
        // of its own: its beacon measurements are ignored. Whenever the leader starts a
        // handover, an attachment or a detachment, the follower starts the same step, to
        // the same cell, at the same simulation time (so the follower's cell is the
        // leader's at every instant). A handover between cells is run by the follower's
        // serving base station like any other (ConnectionControlEnb::groupHandover()),
        // with no measurement report from the follower. Empty: the UE decides alone.
        string handoverLeader = default("");

        bool hasCollector = default(false); // True when node has a collector module (ueCollector/nrUeCollector) for this PHY module

        @signal[servingCell];
        @statistic[servingCell](title="ID of the serving cell for the UE"; unit=""; source="servingCell"; record=vector);
        // Handover procedure events, for observation only (emitting them changes nothing):
        // handoverReport when the UE sends a measurement report to its serving cell
        // (value: the reported best cell); handoverStart when it starts executing a
        // handover, an attachment or a detachment (value: the target cell, 0 when
        // detaching), i.e. on the handover command, after which the configured
        // handoverDetachmentTime + handoverAttachmentTime pass before servingCell
        // records the completion.
        @signal[handoverReport](type=long);
        @statistic[handoverReport](title="cell reported in a measurement report"; unit=""; source="handoverReport"; record=count,vector; interpolationmode=none);
        @signal[handoverStart](type=long);
        @statistic[handoverStart](title="target cell of a handover execution start"; unit=""; source="handoverStart"; record=count,vector; interpolationmode=none);

}
