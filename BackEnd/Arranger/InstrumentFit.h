#pragma once

#include "Audio/SampleBank.h"
#include "Studio.h"

#include <functional>
#include <map>
#include <span>

namespace Arranger
{
    enum class FitMode
    {
        Automatic,
        Manual
    };

    struct Fit
    {
        int Id = 0;
        int Grid = 4;
        bool Optimized = false;
        Interpreter::MidiToParamOptions Settings;
        bool Drum = false;
        std::string Unavailable;
        int Score = -1;
        double Rules = 0, Retention = 0, Pitch = 0, Timing = 0, Texture = 0;
        size_t Samples = 0, Loops = 0;
        int AttackMs = 0, AudibleMs = 0;
        double TailShare = 0, Brightness = 0;
        bool Rendered = false;
        Audio::MixStats Sound;
        Interpreter::ParamPlan Plan;

        // 应用与试听一致的设置，保留声部选择。鼓位需要用户在游戏中另行确认。
        void ApplyTo(BackEnd::Studio& studio) const;
    };

    struct Comparison
    {
        std::vector<Fit> Rows;
        bool Inferred = false;
        bool AcousticRanking = false;
        int Recommendation = 0;
        Audio::Catalog Catalog;
    };

    // 对工坊快照执行。更换候选乐器不会改变当前乐器的布局、声部和导出设置。
    Comparison Compare(BackEnd::Studio input, const std::filesystem::path& sampleRoot, std::stop_token stop = {});

    using GridComparisons = std::map<int, Comparison>;
    // 每件乐器只加载一次采样。回调报告已完成全部量化的乐器数，取消时不返回部分结果。
    GridComparisons CompareGrids(BackEnd::Studio input, const std::filesystem::path& sampleRoot,
                                 std::span<const int> grids, std::stop_token stop = {},
                                 const std::function<void(size_t)>& progress = {}, FitMode mode = FitMode::Automatic);
}
