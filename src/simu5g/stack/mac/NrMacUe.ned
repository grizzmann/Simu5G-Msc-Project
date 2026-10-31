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

package simu5g.stack.mac;

//
// Provides functionalities for the Medium Access Control (MAC) of the
// New Radio (NR) protocol stack at the User Equipment (UE) side. In particular, it extends
// the ~LteMacUe module by redefining functions to support different numerology
// parameterizations.
//
module NrMacUe extends LteMacUe
{
    parameters:
        @class("NrMacUe");
        harqProcesses = default(5);
        raResponseWindow = default(20);        // NR: longer RA response window
        retxBsrTimer = default(320);           // NR: longer BSR retransmission timer

        // UE-local slot timing on links with service-link flight time (NTN, see
        // NtnChannelModel.ntnPropagationDelay): the UE's slot boundaries follow
        // the downlink as received -- the serving cell's slot grid shifted by
        // the flight time plus slotAlignmentGuard -- as a real UE derives its
        // timing from the received signal. Without it every reception waits
        // for the next slot boundary of the gNB grid, so each hop is rounded
        // up to whole slots. No effect while the flight time is zero
        // (terrestrial links, ntnPropagationDelay=false).
        bool slotAlignment = default(true);
        // Margin by which a slot boundary follows the received frame end. It
        // must exceed the largest flight-time change between two position
        // updates, |range rate| x mobility updateInterval / c (about 2.3 us for
        // a LEO at low elevation and a 100 ms update interval), and stay below
        // half a slot. Frames that still arrive late are counted in the scalar
        // slotAlignmentLateArrivals.
        double slotAlignmentGuard @unit(s) = default(10us);
}
