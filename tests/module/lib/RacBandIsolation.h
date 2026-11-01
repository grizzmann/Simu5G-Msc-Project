// Test-only RAC allocation examples. Distributed under the repository's LICENSE.md.
#ifndef SIMU5G_TEST_RAC_BAND_ISOLATION_H
#define SIMU5G_TEST_RAC_BAND_ISOLATION_H

#include <array>
#include <iostream>
#include <set>
#include <vector>
#include "simu5g/common/binder/Binder.h"
#include "simu5g/common/cellInfo/CellInfo.h"
#include "simu5g/stack/mac/LteMacEnb.h"
#include "simu5g/stack/mac/allocator/LteAllocationModule.h"
#include "simu5g/stack/mac/amc/LteAmc.h"
#include "simu5g/stack/mac/amc/UserTxParams.h"

namespace simu5g::moduletest::rac {

inline void require(bool condition, const char *message)
{
    if (!condition)
        throw omnetpp::cRuntimeError("RacBandIsolation: %s", message);
}

class Runner
{
  public:
    virtual ~Runner() = default;
    virtual void runChecks() = 0;
};

// Exercise the real LTE/NR RAC scheduler and allocator after normal network
// initialization. Only its inputs (successful pending requests, per-UE AMC
// parameters, common exclusions and pre-existing occupancy) are controlled.
template<class Base> class Scheduler : public Base, public Runner
{
  public:
    void runChecks() override
    {
        Enter_Method_Silent();
        const GHz frequency(2);
        std::vector<MacNodeId> ues;
        for (MacNodeId id : this->binder_->getCarrierUeSet(frequency))
            if (this->binder_->getServingNode(id) == this->mac_->getMacCellId())
                ues.push_back(id);
        require(ues.size() == 2, "fixture requires two attached UEs");
        require(this->mac_->getCellInfo()->getNumBands() == 6, "fixture requires six resource bands");
        for (MacNodeId id : ues)
            this->mac_->getAmc()->attachUser(id, UL);

        using Bands = std::set<Band>;
        const Bands lower{0, 1, 2}, upper{3, 4, 5}, all{0, 1, 2, 3, 4, 5};
        struct Example {
            const char *name;
            Bands a, b, excluded;
            bool servedA, servedB;
            bool nullMask = false;
            bool occupyOverlap = false;
            Cqi cqi = 7;
        };
        const std::vector<Example> examples{
            {"disjoint", lower, upper, {}, true, true},
            {"disjoint-reversed", upper, lower, {}, true, true},
            {"overlap", {0, 1, 2, 3}, {2, 3, 4, 5}, {}, true, true},
            {"overlap-reversed", {2, 3, 4, 5}, {0, 1, 2, 3}, {}, true, true},
            {"common-reservations", lower, upper, {0, 3}, true, true},
            {"first-UE-ineligible", lower, upper, lower, false, true},
            {"identical-eligibility", all, all, {}, true, true},
            {"one-free-band", {0}, {0}, {1, 2, 3, 4, 5}, true, false},
            {"all-reserved", all, all, all, false, false},
            {"null-common-mask", lower, upper, {}, true, true, true},
            {"occupied-overlap", {0, 1, 2, 3}, {2, 3, 4, 5}, {}, true, true, false, true},
            {"robust-fallback", lower, upper, {0, 3}, true, true, false, false, 0},
        };

        for (const auto& example : examples) {
            this->resetAllocator();
            this->scheduleList_[frequency].clear();
            this->racStatus_[frequency].clear();
            for (unsigned i = 0; i < 2; ++i) {
                UserTxParams params;
                params.writeTxMode(TRANSMIT_DIVERSITY);
                params.writeRank(1);
                params.writeCqi({example.cqi});
                params.writeBands(i == 0 ? example.a : example.b);
                params.writeAntennas({MACRO});
                this->mac_->getAmc()->setTxParams(ues[i], UL, params, frequency);
            }

            BandLimitVector common;
            for (Band band = 0; band < 6; ++band) {
                BandLimit limit(band);
                for (auto& value : limit.limit_)
                    value = example.excluded.count(band) ? -2 : -1;
                common.push_back(limit);
            }
            const BandLimitVector original = common;
            if (example.occupyOverlap)
                require(this->allocator_->addBlocks(MACRO, Band(2), ues[0], 1, 1), "could not reserve occupied overlap");
            std::array<std::array<unsigned, 6>, 2> before{};
            for (unsigned i = 0; i < 2; ++i)
                for (Band band = 0; band < 6; ++band)
                    before[i][band] = this->allocator_->getBlocks(MACRO, band, ues[i]);

            // Reverse request insertion order too: the map's scheduling order is
            // independent of arrival order, and each user keeps its own mask.
            this->signalRac(ues[1], frequency);
            this->signalRac(ues[0], frequency);
            Base::racschedule(frequency, example.nullMask ? nullptr : &common);

            for (unsigned band = 0; band < common.size(); ++band)
                require(common[band].band_ == original[band].band_ && common[band].limit_ == original[band].limit_,
                        "RAC modified the caller's common restrictions");
            for (unsigned i = 0; i < 2; ++i) {
                unsigned blocks = 0;
                for (const auto& [key, count] : this->scheduleList_[frequency])
                    if (key.first.getNodeId() == ues[i])
                        blocks += count;
                require((blocks > 0) == (i == 0 ? example.servedA : example.servedB),
                        "wrong UE served despite free eligible resources, or reserved resources were granted");
                unsigned allocated = 0;
                for (Band band = 0; band < 6; ++band) {
                    const unsigned added = this->allocator_->getBlocks(MACRO, band, ues[i]) - before[i][band];
                    if (added > 0) {
                        require((i == 0 ? example.a : example.b).count(band), "allocation outside this UE's eligibility");
                        require(!example.excluded.count(band), "allocation on a common reserved band");
                        require(!(example.occupyOverlap && band == 2), "allocation on an occupied band");
                    }
                    allocated += added;
                }
                require(allocated == blocks, "grant and allocator disagree");
            }
            for (Band band = 0; band < 6; ++band)
                require(this->allocator_->getAllocatedBlocks(MAIN_PLANE, MACRO, band) <= 1,
                        "different UEs were allocated the same resource block");
            require(this->racStatus_[frequency].empty(), "requests were left pending after RAC scheduling");
            std::cout << "RAC band isolation " << this->par("rat").stringValue() << " " << example.name << " PASS" << std::endl;
        }
        // These synthetic requests must not escape into actual MAC grants.
        this->scheduleList_[frequency].clear();
        this->resetAllocator();
        std::cout << "RAC band isolation " << this->par("rat").stringValue() << ": 12 cases PASS" << std::endl;
    }
};

class Checker : public omnetpp::cSimpleModule
{
  protected:
    void initialize() override { scheduleAt(omnetpp::SimTime(0.03), new omnetpp::cMessage("check")); }
    void handleMessage(omnetpp::cMessage *message) override
    {
        delete message;
        auto *runner = dynamic_cast<Runner *>(getModuleByPath(par("schedulerModule").stringValue()));
        require(runner != nullptr, "missing scheduler probe");
        runner->runChecks();
    }
};

} // namespace simu5g::moduletest::rac
#endif
