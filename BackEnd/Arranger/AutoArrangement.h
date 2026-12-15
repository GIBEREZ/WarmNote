#pragma once

#include "FitScoring.h"

namespace Arranger
{
    // 单件乐器、单档量化。只写入本次候选，工坊由用户点击应用后再改变。
    void EvaluateArrangement(const BackEnd::Studio& studio, const Audio::Bank& bank,
                             const Scoring::Reference& reference, Fit& result, FitMode mode, std::stop_token stop);
}
