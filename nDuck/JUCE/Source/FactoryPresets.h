#pragma once

#include <array>
#include "Parameters.h"

namespace NDuck
{
struct FactoryPreset
{
    const char* name;
    int shapeIndex;          // DuckCurve::getFactoryShapes()
    int rateIndex;           // params::kRates
    params::TriggerMode mode;
    float depth;
    float smoothMs;
    float mix;
};

// Rate indices: 1/1 = 2, 1/2 = 4, 1/4 = 7, 1/8 = 10. Unlisted parameters are reset to defaults.
inline const std::array<FactoryPreset, 10> kFactoryPresets { {
    { "Classic Pump 1/4",     0, 7,  params::TriggerMode::sync,  100.0f, 1.0f, 100.0f },
    { "Short Duck 1/4",       1, 7,  params::TriggerMode::sync,  100.0f, 1.0f, 100.0f },
    { "Long Duck 1/2",        2, 4,  params::TriggerMode::sync,  100.0f, 1.5f, 100.0f },
    { "Hold & Release 1/4",   3, 7,  params::TriggerMode::sync,  100.0f, 1.0f, 100.0f },
    { "Gentle Glue 1/4",      4, 7,  params::TriggerMode::sync,   60.0f, 2.0f, 100.0f },
    { "Hard Cut 1/8",         5, 10, params::TriggerMode::sync,  100.0f, 2.0f, 100.0f },
    { "Swell 1/1",            6, 2,  params::TriggerMode::sync,  100.0f, 1.0f, 100.0f },
    { "Sine Wobble 1/8",      7, 10, params::TriggerMode::sync,   70.0f, 0.5f, 100.0f },
    { "Double Pump 1/2",      8, 4,  params::TriggerMode::sync,  100.0f, 1.0f, 100.0f },
    { "Parallel Pump 1/4",    0, 7,  params::TriggerMode::sync,  100.0f, 1.0f, 50.0f },
} };
} // namespace NDuck
