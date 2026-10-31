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

#include "simu5g/stack/phy/channelmodel/NodeMotionRegistry.h"

#include <memory>

#include <inet/mobility/contract/IMobility.h>

namespace simu5g {

using namespace inet;

std::map<const cSimulation *, NodeMotionRegistry *>& NodeMotionRegistry::registries()
{
    static std::map<const cSimulation *, NodeMotionRegistry *> instances;
    return instances;
}

NodeMotionRegistry *NodeMotionRegistry::acquire()
{
    cSimulation *simulation = cSimulation::getActiveSimulation();
    auto it = registries().find(simulation);
    NodeMotionRegistry *registry = it != registries().end() ? it->second : nullptr;
    if (registry == nullptr) {
        // stored only once subscribed, so a failed subscription leaves no
        // registry that would never receive a report
        std::unique_ptr<NodeMotionRegistry> created(new NodeMotionRegistry(simulation));
        simulation->getSystemModule()->subscribe(IMobility::mobilityStateChangedSignal, created.get());
        registry = created.release();
        registries()[simulation] = registry;
    }
    ++registry->users_;
    return registry;
}

void NodeMotionRegistry::release()
{
    if (--users_ > 0)
        return;
    registries().erase(simulation_);
    // the cListener destructor unsubscribes it from the network, which is
    // still there: a network deletes its submodules first
    delete this;
}

Coord NodeMotionRegistry::getVelocity(const cModule *node) const
{
    if (node == nullptr)
        return Coord::ZERO;
    auto it = nodes_.find(node->getId());
    return it != nodes_.end() ? it->second.velocity : Coord::ZERO;
}

double NodeMotionRegistry::getTravelledDistance(const cModule *node) const
{
    if (node == nullptr)
        return 0;
    auto it = nodes_.find(node->getId());
    return it != nodes_.end() ? it->second.travelledDistance : 0;
}

Coord NodeMotionRegistry::getDisplacement(const cModule *node, simtime_t now) const
{
    if (node == nullptr)
        return Coord::ZERO;
    auto it = nodes_.find(node->getId());
    if (it == nodes_.end())
        return Coord::ZERO;
    const NodeMotion& motion = it->second;
    return motion.displacement + motion.velocity * (now - motion.reportTime).dbl();
}

void NodeMotionRegistry::refresh()
{
    if (!reported_)
        return;
    reported_ = false;
    const simtime_t now = simulation_->getSimTime();
    for (auto it = nodes_.begin(); it != nodes_.end(); ) {
        auto *mobility = dynamic_cast<IMobility *>(simulation_->getModule(it->second.mobilityId));
        if (mobility == nullptr) {
            // the node (or its mobility model) has been deleted
            it = nodes_.erase(it);
            continue;
        }
        // not the older reports: their models would move to answer. No time
        // has passed since a report at the current time, so the displacement
        // integrated up to it does not depend on the velocity read now.
        if (it->second.reportTime == now)
            it->second.velocity = mobility->getCurrentVelocity();
        ++it;
    }
}

void NodeMotionRegistry::receiveSignal(cComponent *source, simsignal_t signalID, cObject *obj, cObject *details)
{
    if (signalID != IMobility::mobilityStateChangedSignal)
        return;

    // only the cellular nodes, whose positions the channel model sees -- not
    // e.g. the background UEs, whose mobility modules live inside a gNodeB
    cModule *mobilityModule = check_and_cast<cModule *>(source);
    cModule *node = mobilityModule->getParentModule();
    if (node == nullptr || node->findSubmodule("cellularNic") == -1)
        return;

    // The mobility model has just updated itself and is reporting it, so
    // reading its velocity now does not make it move again
    NodeMotion& motion = nodes_[node->getId()];
    auto *mobility = check_and_cast<IMobility *>(obj);
    const Coord position = mobility->getCurrentPosition();
    const simtime_t now = simulation_->getSimTime();
    if (motion.mobilityId != -1) {
        motion.travelledDistance += position.distance(motion.position);
        // the previous velocity held since the previous report
        motion.displacement += motion.velocity * (now - motion.reportTime).dbl();
    }
    motion.position = position;
    motion.mobilityId = mobilityModule->getId();
    motion.velocity = mobility->getCurrentVelocity();
    motion.reportTime = now;
    reported_ = true;
}

} //namespace
