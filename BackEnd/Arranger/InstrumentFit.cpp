#include "InstrumentFit.h"
#include "Instrument/InstrumentRegistry.h"
#include "AutoArrangement.h"

#include <cmath>
#include <future>

namespace Arranger
{
    using BackEnd::Studio;
    namespace
    {
        void Summarize(const Audio::Bank& bank, Fit& row)
        {
            row.Samples = bank.size();
            if (bank.empty()) return;
            std::vector<int> attack, audible;
            std::vector<double> tail, brightness;
            for (const auto& s : bank)
            {
                row.Loops += s.File.LoopEnd != 0;
                attack.push_back(s.Tone.AttackMs);
                audible.push_back(s.Tone.AudibleMs);
                tail.push_back(s.Tone.TailShare);
                brightness.push_back(s.Tone.Brightness);
            }
            auto median = [](auto& values)
            {
                std::ranges::sort(values);
                return (values[(values.size() - 1) / 2] + values[values.size() / 2]) / 2;
            };
            row.AttackMs = median(attack);
            row.AudibleMs = median(audible);
            row.TailShare = median(tail);
            row.Brightness = median(brightness);
        }

        void Rank(Comparison& result)
        {
            // 一首歌的旋律候选统一使用同一套权重，缺采样时不把缺失值当作零分。
            result.AcousticRanking =
                std::ranges::any_of(result.Rows, [](const Fit& r) { return !r.Drum && r.Rendered; }) &&
                std::ranges::none_of(result.Rows,
                                     [](const Fit& r) { return !r.Drum && r.Unavailable.empty() && !r.Rendered; });
            for (auto& row : result.Rows)
            {
                if (!row.Unavailable.empty()) continue;
                const bool acoustic = row.Drum ? row.Rendered : result.AcousticRanking;
                row.Score = int(std::round(100 * Scoring::Value(row, acoustic)));
            }
            std::ranges::stable_sort(result.Rows,
                                     [](const Fit& a, const Fit& b)
                                     {
                                         auto group = [](const Fit& r) { return r.Drum ? 1 : r.Score < 0 ? 2 : 0; };
                                         return group(a) == group(b) ? a.Score > b.Score : group(a) < group(b);
                                     });
            for (const auto& row : result.Rows)
                if (!row.Drum && row.Score >= 75 && row.Retention >= .8 && row.Pitch >= .75 && row.Timing >= .65)
                {
                    result.Recommendation = row.Id;
                    break;
                }
        }
    }

    void Fit::ApplyTo(Studio& studio) const
    {
        if (Score < 0) return;
        studio.SelectInstrument(Id);
        studio.Grid = Grid;
        // 只应用编曲参数，不替用户确认鼓位，也不修改用户选定的声部。
        if (!Drum) studio.Settings = Settings;
    }

    Comparison Compare(Studio input, const std::filesystem::path& sampleRoot, std::stop_token stop)
    {
        const int grid = input.Grid;
        auto results = CompareGrids(std::move(input), sampleRoot, {&grid, 1}, stop);
        if (results.empty()) return {};
        return std::move(results.begin()->second);
    }

    GridComparisons CompareGrids(Studio input, const std::filesystem::path& sampleRoot, std::span<const int> grids,
                                 std::stop_token stop, const std::function<void(size_t)>& progress, FitMode mode)
    {
        if (stop.stop_requested() || grids.empty()) return {};
        GridComparisons results;
        // 未导入曲目时只展示音色特征。
        if (input.Midi.Notes.empty())
            results.try_emplace(input.Grid);
        else
            for (const auto grid : grids)
                results.try_emplace(grid);
        auto catalog = Audio::ReadCatalog(sampleRoot);
        const auto melodic = Scoring::BuildReference(input, false);
        const auto drums = Scoring::BuildReference(input, true);
        const auto current = input.Instrument;
        const auto settings = input.Settings;
        size_t completed = 0;
        for (const auto& profile : Instrument::All())
        {
            if (stop.stop_requested()) return {};
            const auto bank = Audio::LoadBank(catalog, profile.Id, stop);
            if (stop.stop_requested()) return {};
            Fit base;
            base.Id = profile.Id;
            base.Drum = profile.Id == MI_WINDFEATHER_DRUM;
            Summarize(bank, base);
            const auto& ref = base.Drum ? drums : melodic;
            input.Instrument = current;
            input.Settings = settings;
            input.SelectInstrument(base.Id);
            if (base.Drum) input.Settings.DrumEnabled = true; // 仅试听，不替用户启用手动键
            if (!profile.DefaultLayout() && !base.Drum)
                base.Unavailable = "PC 键位待核实";
            else if (!ref.Count)
                base.Unavailable = base.Drum ? "没有选中的鼓轨" : "未选旋律声部";

            // 每档独立编曲和混音。只共享只读的采样与原曲目标，切换乐器前等待本组结束。
            std::vector<std::future<void>> jobs;
            for (auto& [grid, result] : results)
            {
                if (stop.stop_requested()) return {};
                auto& row = result.Rows.emplace_back(base);
                row.Grid = grid;
                if (!row.Unavailable.empty()) continue;
                const auto evaluate = [&input, &bank, &ref, &row, mode, stop]
                { EvaluateArrangement(input, bank, ref, row, mode, stop); };
                if (results.size() == 1)
                    evaluate();
                else
                    jobs.push_back(std::async(std::launch::async, evaluate));
            }
            for (auto& job : jobs)
                job.get();
            if (stop.stop_requested()) return {};
            if (progress) progress(++completed);
        }
        if (stop.stop_requested()) return {};
        for (auto& [grid, result] : results)
        {
            result.Catalog = catalog;
            result.Inferred = melodic.Inferred;
            Rank(result);
        }
        return results;
    }
}
