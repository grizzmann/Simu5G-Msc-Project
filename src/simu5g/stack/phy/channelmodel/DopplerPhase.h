// Copyright (C) 2026. Distributed under the license in the repository root.
#ifndef SIMU5G_DOPPLERPHASE_H
#define SIMU5G_DOPPLERPHASE_H

#include <cmath>
#include <stdexcept>

namespace simu5g {

// Integral of frequency samples using the trapezoidal rule. The first sample
// defines the phase origin; changing frequency never rewrites earlier phase.
// Accuracy depends on the sampling interval, not the absolute simulation epoch.
class DopplerPhase
{
    bool initialized_ = false;
    double time_ = 0;
    double frequency_ = 0;
    double cycles_ = 0;

  public:
    double cycles() const { return cycles_; }

    double advance(double time, double frequency)
    {
        if (!std::isfinite(time) || !std::isfinite(frequency) || frequency < 0)
            throw std::invalid_argument("Doppler phase requires finite time and nonnegative frequency");
        if (initialized_ && time < time_)
            throw std::invalid_argument("Doppler phase samples must be chronological");
        if (initialized_)
            cycles_ += 0.5 * (frequency_ + frequency) * (time - time_);
        initialized_ = true;
        time_ = time;
        frequency_ = frequency;
        return cycles_;
    }
};
}
#endif
