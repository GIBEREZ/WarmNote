#pragma once

#include "ConversionPlan.h"

#include <filesystem>
#include <span>

namespace Interpreter
{
    enum class ParamWriteResult
    {
        Success,
        DirectoryFailed,
        OpenFailed,
        WriteFailed,
        InvalidKeys,
        ValidationFailed
    };

    [[nodiscard]] ParamWriteResult WriteArrangedParam(const std::filesystem::path& output_path,
                                                      const MidiToParamOptions& options, const ParamPlan& plan);

    // 使用报告中的 BPM 和时长写出 V1 谱面，成功后补全记录、分段和按键统计。
    [[nodiscard]] ParamWriteResult WriteParam(const std::filesystem::path& output_path,
                                              const MidiToParamOptions& options,
                                              std::span<const Instrument::KeySlot> slots, MidiToParamReport& report);
}
