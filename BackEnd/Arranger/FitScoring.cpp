#include "FitScoring.h"
#include "Quantizer.h"

#include <bitset>
#include <cmath>
#include <map>

namespace Arranger::Scoring
{
    using namespace Interpreter;
    using BackEnd::Studio;

    // 显式指定的主旋律优先。无标注时，每个起音簇取最高声部作为可解释的近似。
    Reference BuildReference(const Studio& input, bool drum)
    {
        Reference ref;
        ref.Targets.resize(input.Midi.Notes.size());
        const auto enabled = [drum](const auto& p) { return p.Enabled(drum) && (drum || p.Channel != 9); };
        ref.Inferred = !drum && std::ranges::none_of(input.Parts, [&](const auto& p)
                                                     { return enabled(p) && p.Role == PartRole::Melody; });
        std::map<uint64_t, size_t> top;
        for (const auto& part : input.Parts)
        {
            if (!enabled(part) || (!drum && !ref.Inferred && part.Role != PartRole::Melody)) continue;
            const auto& tempo = input.Midi.TempoFor(part.Track);
            for (const auto i : part.Notes)
            {
                const auto& n = input.Midi.Notes[i];
                const auto start = tempo.TickToMicroseconds(n.StartTick);
                const auto release = n.KeyReleaseTick > n.StartTick ? n.KeyReleaseTick : n.EndTick;
                const auto duration = (tempo.TickToMicroseconds(release) - start) / 1000;
                ref.Targets[i] = {!ref.Inferred, drum ? 80 : int(std::min<uint64_t>(duration, 30000))};
                if (!ref.Inferred)
                {
                    ++ref.Count;
                    continue;
                }
                auto [it, fresh] = top.emplace((start + 15000) / 30000, i);
                if (!fresh && input.Midi.Notes[it->second].Pitch < n.Pitch) it->second = i;
            }
        }
        for (const auto& [_, i] : top)
        {
            ref.Targets[i].Lead = true;
            ++ref.Count;
        }
        return ref;
    }

    static double Harmony(const Studio& input, const ParamPlan& plan)
    {
        // 只比较原本需要和声的格。八度重复不增加音级数，单声部曲目不强求和弦。
        struct Chord
        {
            std::bitset<12> Source, Output;
        };
        std::map<size_t, Chord> chords;
        const Quantizer grid(plan.Report.OutputBpm);
        for (const auto& part : input.Parts)
        {
            if (!part.Selected || part.Channel == 9) continue;
            const auto& tempo = input.Midi.TempoFor(part.Track);
            for (const auto i : part.Notes)
            {
                const auto& n = input.Midi.Notes[i];
                const auto us = tempo.TickToMicroseconds(n.StartTick);
                const auto& r = plan.Report;
                const int shift = r.FinalTranspose && us / 1000 >= r.ChangeMs ? *r.FinalTranspose : r.Transpose;
                chords[grid.SlotIndex(us)].Source.set((n.Pitch + shift + 12) % 12);
            }
        }
        for (const auto& n : plan.Notes)
            chords[n.Slot].Output.set(n.Pitch % 12);
        double kept = 0, requested = 0;
        for (const auto& [_, c] : chords)
        {
            if (c.Source.count() < 2) continue;
            // 对独奏改编，保住两个不同音级已有部分和声，不要求复制钢琴的全部叠音。
            requested += std::min(2, int(c.Source.count()) - 1);
            kept += std::clamp(int((c.Source & c.Output).count()) - 1, 0, 2);
        }
        const double balance = double(plan.Report.WrittenNoteCount) / plan.Report.SelectedNoteCount;
        const double weight = std::min(.65, requested * 3 / plan.Report.SelectedNoteCount);
        return requested ? std::lerp(balance, kept / requested, weight) : balance;
    }

    void MeasureRules(const Studio& input, const Reference& ref, Fit& row)
    {
        const auto& report = row.Plan.Report;
        size_t kept = 0, intervals = 0;
        double pitch = 0, contour = 0, timing = 0;
        std::map<size_t, std::pair<size_t, int>> previous;
        for (const auto& note : row.Plan.Notes)
        {
            if (!ref.Targets[note.SourceIndex].Lead) continue;
            const auto& n = input.Midi.Notes[note.SourceIndex];
            const auto us = input.Midi.TempoFor(n.TrackIndex).TickToMicroseconds(n.StartTick);
            const double sourceMs =
                row.Drum && input.Settings.DrumBpm
                    ? 60000. * n.StartTick /
                          (input.Settings.DrumBpm * double(input.Midi.TimeDivision.TicksPerQuarterNote))
                    : us / 1000.;
            const double error = std::abs(60000. * note.Slot / report.OutputBpm - sourceMs);
            timing += 1. / (1. + std::pow(error / 85., 2));
            ++kept;
            if (row.Drum) continue;
            const int shift =
                report.FinalTranspose && us / 1000 >= report.ChangeMs ? *report.FinalTranspose : report.Transpose;
            // 整体移调和整段升降八度不扣音程分，折回造成的大跳单独扣分。
            const int offset = note.Pitch - n.Pitch - shift;
            const int diff = std::abs(offset) % 12;
            pitch += 1. / (1 + std::min(diff, 12 - diff));
            auto [it, fresh] = previous.try_emplace(note.Part, note.Slot, offset);
            if (!fresh && it->second.first < note.Slot)
            {
                ++intervals;
                contour += std::max(0., 1. - std::abs(offset - it->second.second) / 6.);
                it->second = {note.Slot, offset};
            }
        }
        row.Retention = double(kept) / std::max<size_t>(1, ref.Count);
        row.Texture = row.Drum ? row.Retention : Harmony(input, row.Plan);
        if (!kept) return;
        row.Timing = timing / kept;
        row.Pitch = intervals ? .6 * pitch / kept + .4 * contour / intervals : pitch / kept;
        row.Rules = row.Drum ? .7 * row.Retention + .3 * row.Timing
                             : .37 * row.Retention + .25 * row.Pitch + .18 * row.Timing + .20 * row.Texture;
    }

    double Value(const Fit& row, bool acoustic)
    {
        const double value =
            acoustic ? .70 * row.Rules + .18 * row.Sound.Clarity + .12 * row.Sound.Articulation : row.Rules;
        // 不能靠剩余的少数清晰起音给残缺旋律打高分。
        return std::min(value, std::sqrt(row.Retention));
    }
}
