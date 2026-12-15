#include "AutoArrangement.h"
#include "Arranger.h"
#include "Instrument/InstrumentRegistry.h"

#include <algorithm>
#include <optional>

namespace Arranger
{
    namespace
    {
        using namespace Interpreter;

        // 初筛只估算主音起音附近的叠音，避免每种参数组合都渲染全曲。
        double Estimate(const Fit& row, const Scoring::Reference& reference)
        {
            const auto& plan = row.Plan;
            if (!row.Samples || !plan.Report.MelodyCount) return row.Rules;
            const double ms = 60000. / plan.Report.OutputBpm;
            double overlap = 0;
            size_t leads = 0;
            for (size_t i = 0; i < plan.Notes.size(); ++i)
            {
                const auto& note = plan.Notes[i];
                if (!reference.Targets[note.SourceIndex].Lead) continue;
                ++leads;
                double pressure = 0;
                // 只看紧邻的八个起音，限制密集和弦的搜索开销。
                for (size_t j = i > 8 ? i - 8 : 0; j < std::min(i + 9, plan.Notes.size()); ++j)
                {
                    const auto& other = plan.Notes[j];
                    if (reference.Targets[other.SourceIndex].Lead) continue;
                    const double age = (double(note.Slot) - other.Slot) * ms;
                    if (age < -60 || age > 350) continue;
                    if (row.Loops && age > (other.HoldMs ? other.HoldMs : plan.TapMs) + 45) continue;
                    pressure += age <= 60 ? 1. : row.TailShare;
                }
                overlap += pressure / (1 + pressure);
            }
            return row.Rules - .12 * overlap / std::max<size_t>(1, leads);
        }

        bool SamePerformance(const ParamPlan& a, const ParamPlan& b)
        {
            return a.TapMs == b.TapMs &&
                   std::ranges::equal(a.Notes, b.Notes,
                                      [](const auto& x, const auto& y)
                                      {
                                          return x.Slot == y.Slot && x.Pitch == y.Pitch && x.HoldMs == y.HoldMs &&
                                                 x.SourceIndex == y.SourceIndex && x.Tremolo == y.Tremolo;
                                      });
        }
    }

    void EvaluateArrangement(const BackEnd::Studio& studio, const Audio::Bank& bank,
                             const Scoring::Reference& reference, Fit& result, FitMode mode, std::stop_token stop)
    {
        result.Settings = studio.Settings;
        const Fit initial = result;
        const auto arrange = [&](Fit& row)
        {
            const auto options = studio.Options(row.Settings, row.Grid);
            row.Unavailable = Arrange(studio.Midi, options, row.Plan);
            if (row.Unavailable.empty()) Scoring::MeasureRules(studio, reference, row);
        };
        const auto render = [&](Fit& row)
        {
            if (!bank.empty() && !stop.stop_requested())
                row.Rendered = Audio::Mix(bank, row.Plan, reference.Targets, row.Sound, stop);
        };

        // 默认方案保留编曲器原有的全曲选调、各声部八度、竖琴分段移调及乐器专用策略。
        arrange(result);
        if (!result.Unavailable.empty() || stop.stop_requested()) return;
        render(result);
        if (stop.stop_requested() || result.Drum || mode == FitMode::Manual) return;

        const auto& profile = *Instrument::Find(result.Id);
        const auto& report = result.Plan.Report;
        const auto& settings = result.Settings;
        double best = Estimate(result, reference);
        std::optional<Fit> candidate;
        auto consider = [&](const MidiToParamOptions& trial)
        {
            if (stop.stop_requested()) return;
            Fit row = initial;
            row.Settings = trial;
            arrange(row);
            if (!row.Unavailable.empty() || row.Retention < result.Retention ||
                row.Plan.Report.WrittenMelodyCount < report.WrittenMelodyCount ||
                SamePerformance(result.Plan, row.Plan))
                return;
            const double value = Estimate(row, reference);
            if (value > best + 1e-6)
            {
                best = value;
                candidate = std::move(row);
            }
        };

        // 按当前谱面遇到的问题分两步试编。已经固定的参数不参与搜索。
        if (report.SemitoneChanges && !report.FinalTranspose && settings.Accidentals == Semitone::Smart)
        {
            auto trial = settings;
            for (auto accidental : {Semitone::Up, Semitone::Down})
            {
                trial.Accidentals = accidental;
                consider(trial);
            }
        }
        if (report.OctaveChanges && !settings.Octave && settings.FoldOctaves)
        {
            auto trial = candidate ? candidate->Settings : settings;
            trial.FoldOctaves = false;
            consider(trial);
        }

        const auto pitchSettings = candidate ? candidate->Settings : settings;
        const int limit = profile.SuggestedPolyphony.value_or(1);
        if (!settings.Polyphony && limit > 1 && report.WrittenNoteCount > report.WrittenMelodyCount)
        {
            auto trial = pitchSettings;
            for (int voices = limit - 1; voices >= 1; --voices)
            {
                trial.Polyphony = voices;
                consider(trial);
            }
        }
        if (profile.Sustain && settings.Sustain && !settings.FluteTremolo && report.HeldNotes &&
            (report.ShortenedNotes || report.ReducedNotes))
        {
            auto trial = candidate ? candidate->Settings : settings;
            trial.Sustain = false;
            consider(trial);
        }
        if (!candidate || stop.stop_requested()) return;

        // 用相同评分比较原方案和入围方案。缺音、发音不足或同分时保留原方案。
        render(*candidate);
        if (stop.stop_requested() || candidate->Rendered != result.Rendered) return;
        if (result.Rendered && candidate->Sound.Articulation + .02 < result.Sound.Articulation) return;
        if (Scoring::Value(*candidate, result.Rendered) <= Scoring::Value(result, result.Rendered) + .001) return;
        candidate->Optimized = true;
        result = std::move(*candidate);
    }
}
