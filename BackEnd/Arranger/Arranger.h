#pragma once
#include "Converter/ConversionPlan.h"
#include "Midi/MidiSong.h"

namespace Arranger
{
    // 分析和写谱共用同一条路径。成功时返回空字符串，失败时不保留上次的计划。
    [[nodiscard]] std::string Arrange(const Interpreter::MidiSong& song, const Interpreter::MidiToParamOptions& options,
                                      Interpreter::ParamPlan& plan);
}
