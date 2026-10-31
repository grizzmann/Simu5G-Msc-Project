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

#ifndef STACK_PHY_CHANNELMODEL_NODEMOTIONREGISTRY_H_
#define STACK_PHY_CHANNELMODEL_NODEMOTIONREGISTRY_H_

#include <map>

#include <inet/common/geometry/common/Coord.h>

#include "simu5g/common/LteDefs.h"

namespace simu5g {

using namespace omnetpp;

/*
 * Velocities, displacements and travelled distances of the cellular nodes,
 * from their mobility reports. One listener on the network serves all the channel models of a
 * simulation, so a mobility report costs one callback, not one per channel
 * model. The first channel model to acquire it creates it and the last one to
 * release it deletes it, so that every run starts with a new one.
 *
 * A velocity is read from the mobility model while it reports, as
 * ChannelAccess reads the position: asking a moving mobility model for its
 * velocity at any other time makes it move first. The initial report of a
 * mobility model that moves along segments (RandomWaypointMobility and the
 * other LineSegmentsMobilityBase models) precedes the computation of its first
 * velocity, so refresh() reads the velocities reported at the current time once
 * more; the channel models call it at INITSTAGE_LAST, when no model moves yet.
 */
class NodeMotionRegistry : public cListener
{
  public:
    // the registry of the active simulation, created on first use
    static NodeMotionRegistry *acquire();
    void release();

    // velocity of a node as of its last report; zero for a node that has not reported
    inet::Coord getVelocity(const cModule *node) const;

    // sum of the straight segments between the positions a node has reported
    double getTravelledDistance(const cModule *node) const;

    /*
     * Displacement of a node from its first report to time now (not before its
     * last report): the integral of its velocity, each reported velocity
     * holding until the next report. It is continuous in time, unlike the
     * reported positions, which change only at the reports, and exact for
     * velocities that change only at reports (e.g. LinearMobility, the
     * segments of RandomWaypointMobility, stops); a velocity that also changes
     * between reports (e.g. a bounce off the constraint area) is held
     * piecewise constant. Zero for a node that has not reported.
     */
    inet::Coord getDisplacement(const cModule *node, simtime_t now) const;

    // reads the velocities reported at the current time once more
    void refresh();

    using cListener::receiveSignal;
    void receiveSignal(cComponent *source, simsignal_t signalID, cObject *obj, cObject *details) override;

  private:
    struct NodeMotion
    {
        int mobilityId = -1;   // module id of the node's mobility model
        inet::Coord velocity;
        inet::Coord position;
        double travelledDistance = 0;
        inet::Coord displacement; // at reportTime
        simtime_t reportTime;     // of the last report
    };

    explicit NodeMotionRegistry(cSimulation *simulation) : simulation_(simulation) {}
    static std::map<const cSimulation *, NodeMotionRegistry *>& registries();

    cSimulation *simulation_;
    int users_ = 0;
    // whether a node has reported since the last refresh()
    bool reported_ = false;
    // keyed by the module id of the node, which is not reused during a run:
    // the entry of a deleted node is never taken for another node
    std::map<int, NodeMotion> nodes_;
};

} //namespace

#endif
