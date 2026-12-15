#pragma once

#include "InstrumentFit.h"

namespace Arranger::Scoring
{
    struct Reference
    {
        std::vector<Audio::Target> Targets;
        size_t Count = 0;
        bool Inferred = false;
    };

    Reference BuildReference(const BackEnd::Studio& input, bool drum);
    void MeasureRules(const BackEnd::Studio& input, const Reference& ref, Fit& row);
    double Value(const Fit& row, bool acoustic);
}
