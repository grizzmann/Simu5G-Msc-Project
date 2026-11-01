// Handover measurement policy. Distributed under the repository's LICENSE.md.
#ifndef SIMU5G_HANDOVERMEASUREMENTS_H
#define SIMU5G_HANDOVERMEASUREMENTS_H

#include <cmath>
#include <map>
#include <optional>
#include "simu5g/common/LteDefs.h"
#include "simu5g/common/LteTypes.h"

namespace simu5g {

/** Measurement/event state for one UE leg's primary carrier. The PHY filters
 * technology and carrier before observation. This is an A3-inspired policy on
 * Simu5G's band-averaged beacon SINR, not a reference-signal measurement model.
 * TS 38.331 v17.0.0: 5.5.3.2, 5.5.4.1, 5.5.4.4 and the Hysteresis IE.
 */
class HandoverMeasurements
{
  public:
    struct Config {
        double hysteresisDb = 1;
        double offsetDb = 0;
        omnetpp::simtime_t timeToTrigger = 0;
        omnetpp::simtime_t maxAge = 2;
        int filterCoefficient = 0;
    };
    struct Measurement {
        double value;
        omnetpp::simtime_t receivedAt;
        std::optional<omnetpp::simtime_t> entrySince;
        std::optional<omnetpp::simtime_t> leaveSince;
        bool eventActive = false;
    };
    struct Decision {
        MacNodeId target;
        double servingValue = -999;
        double targetValue = -999;
    };

  private:
    Config config_;
    std::map<MacNodeId, Measurement> measurements_;
    MacNodeId serving_ = NODEID_NONE;

    static bool halfDb(double value) { return std::isfinite(value) && std::floor(2 * value) == 2 * value; }

  public:
    void configure(const Config& config)
    {
        if (!halfDb(config.hysteresisDb) || config.hysteresisDb < 0 || config.hysteresisDb > 15)
            throw omnetpp::cRuntimeError("handoverHysteresis must be 0..15 dB in 0.5-dB steps");
        if (!halfDb(config.offsetDb) || std::abs(config.offsetDb) > 15)
            throw omnetpp::cRuntimeError("handoverA3Offset must be -15..15 dB in 0.5-dB steps");
        if (config.timeToTrigger < 0 || config.maxAge <= 0)
            throw omnetpp::cRuntimeError("handoverTimeToTrigger must be nonnegative and handoverMeasurementMaxAge must be positive");
        const int k = config.filterCoefficient;
        if (!(k >= 0 && (k <= 9 || k == 11 || k == 13 || k == 15 || k == 17 || k == 19)))
            throw omnetpp::cRuntimeError("handoverFilterCoefficient must be 0..9, 11, 13, 15, 17 or 19");
        config_ = config;
        measurements_.clear();
        serving_ = NODEID_NONE;
    }

    bool observe(MacNodeId cell, double value, omnetpp::simtime_t now)
    {
        if (cell == NODEID_NONE || !std::isfinite(value))
            return false;
        auto it = measurements_.find(cell);
        if (it != measurements_.end() && now < it->second.receivedAt)
            return false;
        if (it == measurements_.end() || now - it->second.receivedAt >= config_.maxAge) {
            measurements_[cell] = Measurement{value, now, {}, {}, false};
            return true;
        }
        auto& measurement = it->second;
        // The specification's coefficient assumes 200-ms input spacing. Preserve
        // its time response for this cell's actual beacon reception interval.
        const double a = std::pow(0.5, config_.filterCoefficient / 4.0);
        const double weight = config_.filterCoefficient == 0 ? 1 :
                -std::expm1(std::log1p(-a) * (now - measurement.receivedAt).dbl() / 0.2);
        measurement.value += weight * (value - measurement.value);
        measurement.receivedAt = now;
        return true;
    }

    const Measurement *find(MacNodeId cell, omnetpp::simtime_t now) const
    {
        auto it = measurements_.find(cell);
        return it != measurements_.end() && now - it->second.receivedAt < config_.maxAge ? &it->second : nullptr;
    }
    const std::map<MacNodeId, Measurement>& all() const { return measurements_; }
    void forget(MacNodeId cell) { measurements_.erase(cell); }
    void resetEvents()
    {
        for (auto& [cell, measurement] : measurements_) {
            measurement.entrySince.reset();
            measurement.leaveSince.reset();
            measurement.eventActive = false;
        }
    }

    Decision evaluate(MacNodeId serving, double minimum, omnetpp::simtime_t now)
    {
        if (serving != serving_) {
            resetEvents();
            serving_ = serving;
        }
        for (auto it = measurements_.begin(); it != measurements_.end(); ) {
            if (now - it->second.receivedAt >= config_.maxAge)
                it = measurements_.erase(it);
            else
                ++it;
        }
        const auto *current = find(serving, now);
        Decision result{serving};
        if (current)
            result.servingValue = result.targetValue = current->value;
        if (serving != NODEID_NONE && current == nullptr) {
            // A missing/stale beacon is not an implemented radio-link-failure
            // detector. Hold attachment, but never compare with a stale sample.
            resetEvents();
            return result;
        }
        const bool coverageRecovery = serving == NODEID_NONE || current->value < minimum;
        if (coverageRecovery)
            result = Decision{NODEID_NONE, current ? current->value : -999, -999};

        for (auto& [cell, measurement] : measurements_) {
            if (cell == serving)
                continue;
            const double difference = current ? measurement.value - current->value : 0;
            const bool entry = difference > config_.offsetDb + config_.hysteresisDb;
            const bool leave = difference < config_.offsetDb - config_.hysteresisDb;
            if (!measurement.eventActive) {
                measurement.leaveSince.reset();
                if (entry && measurement.value >= minimum) {
                    if (!measurement.entrySince)
                        measurement.entrySince = now;
                    if (now - *measurement.entrySince >= config_.timeToTrigger) {
                        measurement.eventActive = true;
                        measurement.entrySince.reset();
                    }
                }
                else
                    measurement.entrySince.reset();
            }
            else if (leave || measurement.value < minimum) {
                if (!measurement.leaveSince)
                    measurement.leaveSince = now;
                if (now - *measurement.leaveSince >= config_.timeToTrigger) {
                    measurement.eventActive = false;
                    measurement.leaveSince.reset();
                }
            }
            else
                measurement.leaveSince.reset();

            // Network policy: even an active A3 event in the hysteresis deadband
            // cannot initiate our automatic handover without current entry
            // eligibility. Explicit network commands remain separate.
            const bool eligible = coverageRecovery || (entry && measurement.eventActive);
            if (measurement.value >= minimum && eligible &&
                    (result.target == serving || result.target == NODEID_NONE || measurement.value > result.targetValue)) {
                result.target = cell;
                result.targetValue = measurement.value;
            }
        }
        return result;
    }

    std::optional<omnetpp::simtime_t> nextEvaluation(omnetpp::simtime_t now) const
    {
        std::optional<omnetpp::simtime_t> next;
        auto consider = [&](omnetpp::simtime_t when) {
            if (when > now && (!next || when < *next))
                next = when;
        };
        for (const auto& [cell, measurement] : measurements_) {
            consider(measurement.receivedAt + config_.maxAge);
            if (measurement.entrySince)
                consider(*measurement.entrySince + config_.timeToTrigger);
            if (measurement.leaveSince)
                consider(*measurement.leaveSince + config_.timeToTrigger);
        }
        return next;
    }
};

} // namespace simu5g
#endif
