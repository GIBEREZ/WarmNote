#include "InstrumentStrategies.h"
#include "Instrument/InstrumentMapper.h"
#include "Instrument/InstrumentRegistry.h"

#include <map>
#include <set>

namespace Arranger::Strategies
{
    void Harp::DetectChange(std::vector<PitchSample>& samples, Interpreter::MidiToParamReport& report) const
    {
        // 只接受前后两段都稳定、后段明显整体升降半音的情况，忽略经过音和短暂离调。
        if (samples.size() < 80) return;
        std::ranges::sort(samples, {}, &PitchSample::TimeUs);
        const Instrument::InstrumentMapper mapper(*Instrument::Find(Id)->DefaultLayout());
        size_t best = 0;
        for (const int delta : {-1, 1})
        {
            size_t before = 0, after = 0, changed = 0;
            std::array<size_t, 12> headClasses{}, tailClasses{};
            const auto misses = [&](int pitch, int d) { return !mapper.HasPitchClass(pitch + report.Transpose + d); };
            for (const auto& sample : samples)
            {
                ++tailClasses[sample.Pitch % 12];
                after += misses(sample.Pitch, 0);
                changed += misses(sample.Pitch, delta);
            }
            for (size_t i = 0; i + 32 <= samples.size(); ++i)
            {
                const auto& s = samples[i];
                const size_t tail = samples.size() - i;
                if (i >= 48 && s.TimeUs != samples[i - 1].TimeUs && s.TimeUs - samples.front().TimeUs >= 12000000 &&
                    samples.back().TimeUs - s.TimeUs >= 8000000 && before * 6 <= i && changed * 6 <= tail &&
                    after * 2 >= tail && after > changed + best &&
                    std::ranges::count_if(headClasses, [](size_t n) { return n >= 2; }) >= 4 &&
                    std::ranges::count_if(tailClasses, [](size_t n) { return n >= 2; }) >= 4)
                {
                    best = after - changed;
                    report.FinalTranspose = report.Transpose + delta;
                    report.ChangeMs = s.TimeUs / 1000;
                }
                before += misses(s.Pitch, 0);
                ++headClasses[s.Pitch % 12];
                --tailClasses[s.Pitch % 12];
                after -= misses(s.Pitch, 0);
                changed -= misses(s.Pitch, delta);
            }
        }
    }

    void Harp::Prepare(std::vector<Candidate>& notes, const Interpreter::MidiToParamOptions& options, int bpm,
                       int limit) const
    {
        if (notes.empty() || limit == 1 || options.Polyphony > 2) return;
        const auto* layout = Instrument::Find(Id)->DefaultLayout();
        const Instrument::InstrumentMapper mapper(*layout);
        const auto range = *layout->NominalRange();
        std::map<size_t, int> lead;
        std::set<size_t> occupied;
        for (const auto& c : notes)
        {
            occupied.insert(c.Note.Slot);
            if (c.Role == PartRole::Melody) lead[c.Note.Slot] = std::max(lead[c.Note.Slot], c.Note.Pitch);
        }

        if (lead.empty()) return;
        const auto divisions = options.GridDivisionsPerQuarter;
        const size_t delay = size_t(divisions / 4);
        const auto near = [bpm](size_t slots, int ms) { return slots * 60000ULL <= uint64_t(ms) * bpm; };
        // 手动模式下 E5、F5 起音较轻。避开紧邻的低音，留出约一个十六分音符。
        const auto quiet = [](int pitch) { return pitch == 76 || pitch == 77; };
        // 同格优先为低音声部安排错开的起音。
        std::ranges::stable_sort(notes,
                                 [](const Candidate& a, const Candidate& b)
                                 {
                                     if (a.Note.Slot != b.Note.Slot) return a.Note.Slot < b.Note.Slot;
                                     if (a.Rank.first != b.Rank.first) return a.Rank.first < b.Rank.first;
                                     return a.Note.Pitch < b.Note.Pitch;
                                 });
        std::vector<Candidate> kept;
        kept.reserve(notes.size());
        for (auto c : notes)
        {
            auto& n = c.Note;
            const auto slot = n.Slot;
            if (c.Role == PartRole::Melody)
            {
                kept.push_back(c);
                continue;
            }
            const auto prev = lead.lower_bound(slot);
            auto next = prev;
            const bool together = next != lead.end() && next->first == slot;
            int ceiling = together ? next->second : 128;
            if (together) ++next;
            if (next != lead.end() && near(next->first - slot, 245))
            {
                if (quiet(next->second) || near(next->first - slot, 100)) continue;
                ceiling = std::min(ceiling, next->second);
            }
            if (prev != lead.begin() && near(slot - std::prev(prev)->first, 280))
            {
                if (!together && near(slot - std::prev(prev)->first, 99)) continue;
                ceiling = std::min(ceiling, std::prev(prev)->second);
            }

            if (ceiling < 128 && n.Pitch > ceiling - 3)
            {
                if (!options.FoldOctaves || options.Octave) continue;
                while (n.Pitch > ceiling - 3)
                    n.Pitch -= 12;
                if (n.Pitch < range.Min || !(n.Key = mapper.Key(n.Pitch))) continue;
                c.OctaveChanged = n.Pitch != c.Original;
            }
            if (together && quiet(lead.at(slot)))
            {
                // 只错开一枚低音，不覆盖已有起音，不把末音拖出原曲。
                auto after = occupied.upper_bound(slot);
                if (delay == 0 || divisions % 4 || near(delay, 99) || after == occupied.end() ||
                    *after <= slot + delay || near(*after - slot - delay, 99) ||
                    (c.Role != PartRole::Bass && n.Pitch >= 60))
                    continue;
                n.Slot += delay;
                occupied.insert(n.Slot);
            }
            kept.push_back(c);
        }
        notes.swap(kept);
    }

    void Harp::Finalize(Interpreter::ParamPlan& plan, const Interpreter::MidiToParamOptions& options) const
    {
        // 细网格允许不同琴弦短暂重叠。只在同键复奏或将超过复音上限时提前收音。
        int tap = Tap(options.ActionDurationMs);
        const auto& profile = *Instrument::Find(Id);
        const auto limit = size_t(options.Polyphony ? options.Polyphony : profile.SuggestedPolyphony.value_or(1));
        std::array<std::optional<size_t>, 128> previous{};
        for (size_t i = 0; i < plan.Notes.size(); ++i)
        {
            const auto& note = plan.Notes[i];
            auto& last = previous[note.Pitch];
            auto bound = last;
            if (i >= limit) bound = std::max(bound.value_or(0), plan.Notes[i - limit].Slot);
            if (bound)
            {
                const int ms = int((note.Slot - *bound) * 60000ULL / plan.Report.OutputBpm);
                tap = std::min(tap, ms - std::min(ms / 3, profile.ReleaseGapMs));
            }
            last = note.Slot;
        }
        plan.TapMs = tap;
    }
}
