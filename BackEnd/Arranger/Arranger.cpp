#include "Arranger.h"
#include "InstrumentStrategies.h"
#include "Quantizer.h"
#include "Instrument/InstrumentMapper.h"
#include "Instrument/InstrumentRegistry.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace Arranger
{
    using namespace Interpreter;

    namespace
    {
        struct Voice
        {
            PartChoice Choice;
            std::array<int, 128> Histogram{};
            int Octave = 0, Trial = 0;
            std::optional<int> Previous;
            int PreviousMapped = -1;
        };

        using Strategies::Candidate;

        int Priority(PartRole role)
        {
            if (role == PartRole::Melody) return 2;
            if (role == PartRole::Bass) return 0;
            return 1;
        }

        // 仅作卷帘分行使用，鼓位没有旋律音高。
        constexpr int DrumLane(int pad) { return 54 + pad * 5; }

        // F/L 较强的第二次击打会晚约 200～300 ms。先把密集重音改为短击，
        // 再按鼓类去重，避免同一时刻已有踩镲时重复触发。
        void ShortenBusyRolls(std::vector<Candidate>& events, std::string_view pads, int bpm)
        {
            std::vector<size_t> accents;
            for (const auto& e : events)
                if (e.Note.Key == pads[3]) accents.push_back(e.Note.Slot);
            if (accents.empty()) return;
            std::ranges::sort(accents);
            accents.erase(std::unique(accents.begin(), accents.end()), accents.end());
            for (auto& e : events)
            {
                auto& note = e.Note;
                if (note.Key != pads[3]) continue;
                const auto it = std::lower_bound(accents.begin(), accents.end(), note.Slot);
                const auto close = [bpm](size_t gap) { return gap * 60000ULL < 1000ULL * bpm; };
                if ((it != accents.begin() && close(note.Slot - *(it - 1))) ||
                    (it + 1 != accents.end() && close(*(it + 1) - note.Slot)))
                {
                    note.Key = pads[2];
                    note.Pitch = DrumLane(2);
                }
            }
        }

        // 先按鼓类去重、取舍，再分手，避免同一鼓点被左右手各打一遍。
        void AssignDrumHands(ParamPlan& plan, std::string_view pads)
        {
            if (pads.size() != 8) return;
            std::array<std::optional<size_t>, 4> previous{};
            std::array<bool, 4> lastRight{};
            size_t slot = 0;
            int balance = 0;
            for (auto& note : plan.Notes)
            {
                if (note.Slot != slot)
                {
                    slot = note.Slot;
                    balance = 0;
                }
                const size_t pad = pads.find(note.Key);
                const bool repeat = previous[pad] &&
                    (slot - *previous[pad]) * 60000ULL <= 300ULL * plan.Report.OutputBpm;
                const bool preferRight = repeat ? !lastRight[pad] : pad >= 2;
                const bool right = balance == 0 ? preferRight : balance > 0;
                balance += right ? -1 : 1;
                previous[pad] = slot;
                lastRight[pad] = right;
                if (right)
                {
                    note.Key = pads[pad + 4];
                    note.Pitch = DrumLane(int(pad) + 4);
                }
            }
        }

        // 优先减少半音修正，再尽量让整个声部落在同一八度偏移内。
        int ChooseKey(std::map<std::pair<size_t, int>, Voice>& voices,
                      const Instrument::InstrumentMapper& mapper, Instrument::Range range,
                      const MidiToParamOptions& options)
        {
            double best = std::numeric_limits<double>::infinity();
            int result = 0;
            for (int shift = options.Transpose.value_or(-6); shift <= options.Transpose.value_or(6); ++shift)
            {
                double cost = .01 * std::abs(shift);
                for (auto& [id, voice] : voices)
                {
                    double lowest = std::numeric_limits<double>::infinity();
                    int octave = 0;
                    for (int oct = options.Octave.value_or(-10); oct <= options.Octave.value_or(10); ++oct)
                    {
                        double penalty = .02 * std::abs(oct);
                        for (int p = 0; p < 128; ++p)
                        {
                            const int weight = voice.Histogram[p];
                            if (!weight) continue;
                            const int target = p + shift + oct * 12;
                            const int distance = std::max({range.Min - target, target - range.Max, 0});
                            if (distance)
                                penalty += weight * ((options.FoldOctaves ? 2. : 16.) + distance * .15);
                            if (!mapper.HasPitchClass(target))
                                penalty += weight * (options.Accidentals == Semitone::Strict ? 1e8 : 6.);
                        }
                        if (penalty < lowest)
                        {
                            lowest = penalty;
                            octave = oct;
                        }
                    }
                    voice.Trial = octave;
                    cost += lowest * (voice.Choice.Role == PartRole::Melody ? 3 : 1);
                }
                if (cost < best)
                {
                    best = cost;
                    result = shift;
                    for (auto& [key, voice] : voices) voice.Octave = voice.Trial;
                }
            }
            return result;
        }

        int Approximate(int target, const Voice& voice, Semitone mode)
        {
            if (mode == Semitone::Up) return target + 1;
            if (mode == Semitone::Down || !voice.Previous) return target - 1;
            if (target == voice.Previous) return voice.PreviousMapped;
            // 两边都只差半音时，优先让相邻旋律保持走向，避免上行或下行变成同音。
            if (target > voice.Previous && target - 1 <= voice.PreviousMapped) return target + 1;
            if (target < voice.Previous && target + 1 >= voice.PreviousMapped) return target - 1;
            return target > voice.Previous ? target - 1 : target + 1;
        }

        // 单音乐器按乐句选择同名音的八度。局部越界时宁可整体移动一句，
        // 避免相邻的 B、C 因逐音折回，听成反向的大跳。
        struct LineNote { int Pitch; bool Melody; };
        void SmoothLine(ParamPlan& plan, const std::vector<LineNote>& original, const Instrument::InstrumentLayout& layout)
        {
            if (plan.Notes.empty()) return;
            struct Step { int Pitch; double Cost; size_t Previous; };
            const auto rows = layout.RowC.size();
            std::vector<Step> path(rows * plan.Notes.size());
            size_t best = 0;
            for (size_t i = 0; i < plan.Notes.size(); ++i)
            {
                const auto& note = plan.Notes[i];
                best = i * rows;
                const bool connected = i && note.Part == plan.Notes[i - 1].Part &&
                    (note.Slot - plan.Notes[i - 1].Slot) * 60000ULL <= 1250ULL * plan.Report.OutputBpm;
                for (size_t j = 0; j < rows; ++j)
                {
                    const int pitch = layout.RowC[j] + note.Pitch % 12;
                    auto& step = path[i * rows + j];
                    step = {pitch, i ? std::numeric_limits<double>::infinity() : 0, 0};
                    for (size_t k = 0; i && k < rows; ++k)
                    {
                        const auto prev = (i - 1) * rows + k;
                        const int motion = pitch - path[prev].Pitch;
                        // 保留主旋律的跳进，伴奏接奏时收窄钢琴左右手间的大跳。
                        int wanted = original[i].Pitch - original[i-1].Pitch;
                        if (!original[i].Melody && std::abs(wanted) >= 10)
                            wanted = int(std::remainder(wanted, 12.));
                        wanted = std::clamp(wanted, -12, 12);
                        const double cost = path[prev].Cost + (connected ? std::abs(motion - wanted) +
                            1.5 * std::max(0, std::abs(motion) - 7) : 0.);
                        if (cost < step.Cost)
                        {
                            step.Cost = cost;
                            step.Previous = prev;
                        }
                    }
                    step.Cost += .1 * std::abs(pitch - note.Pitch);
                    if (step.Cost < path[best].Cost) best = i * rows + j;
                }
            }
            const Instrument::InstrumentMapper mapper(layout);
            plan.Report.OctaveChanges = 0;
            for (size_t i = plan.Notes.size(); i-- > 0;)
            {
                auto& note = plan.Notes[i];
                note.Pitch = path[best].Pitch;
                note.Key = mapper.Key(note.Pitch);
                plan.Report.OctaveChanges += note.Pitch != original[i].Pitch;
                best = path[best].Previous;
            }
        }

        void Articulate(ParamPlan& plan, const Instrument::InstrumentProfile& profile, int limit,
                        const MidiToParamOptions& options)
        {
            std::array<size_t, 128> next{};
            constexpr auto last = std::numeric_limits<size_t>::max();
            next.fill(last);
            auto& report = plan.Report;
            report.HeldNotes = 0;
            for (size_t i = plan.Notes.size(); i-- > 0;)
            {
                auto& note = plan.Notes[i];
                auto& slot = next[limit == 1 ? 0 : note.Pitch];
                // 管乐短音需要时间建立音高。仅使用单音模式下现有的空隙，不移动后续起音。
                const int attack = options.Sustain && limit == 1 ? profile.MinHoldMs : 0;
                int duration = std::max(note.HoldMs, attack);
                if (duration && slot != last && (profile.ReleaseGapMs || attack))
                {
                    const int ms = int((slot - note.Slot) * 60000ULL / report.OutputBpm);
                    const int available = ms - std::min(ms / 3, profile.ReleaseGapMs);
                    duration = std::min(duration, available);
                }
                report.ShortenedNotes += duration < note.HoldMs;
                note.HoldMs = duration > plan.TapMs ? duration : 0;
                slot = note.Slot;
                note.Tremolo = options.FluteTremolo && limit == 1 && profile.HasAction("Tremolo") &&
                               note.HoldMs >= 700;
                report.TremoloNotes += note.Tremolo;
                report.HeldNotes += note.HoldMs > 0 && !note.Tremolo;
            }
        }

        // 同格同键只起音一次。旧长音占用复音数，必要时提前松开优先级较低的键。
        void Reduce(std::vector<Candidate>& events, int limit, ParamPlan& plan,
                    const Instrument::InstrumentLayout* smooth, int phraseSlots, bool drum,
                    const Strategies::Strategy& strategy)
        {
            std::vector<LineNote> original;
            auto& report = plan.Report;
            std::ranges::stable_sort(events, [](const Candidate& a, const Candidate& b) {
                if (a.Note.Slot != b.Note.Slot) return a.Note.Slot < b.Note.Slot;
                if (a.Note.Pitch != b.Note.Pitch) return a.Note.Pitch < b.Note.Pitch;
                return a.Note.Part < b.Note.Part;
            });
            struct Active { size_t Index; std::pair<int, int> Rank; };
            std::vector<Active> active;
            std::vector<size_t> melody;
            if (phraseSlots)
                for (const auto& item : events)
                    if (item.Rank.first == Priority(PartRole::Melody))
                        melody.push_back(item.Note.Slot);
            const auto elapsed = [&](size_t i, size_t slot) {
                return (slot - plan.Notes[i].Slot) * 60000ULL / report.OutputBpm;
            };
            for (auto begin = events.begin(); begin != events.end();)
            {
                const size_t slot = begin->Note.Slot;
                const auto end = std::find_if(begin, events.end(), [slot](const Candidate& item) {
                    return item.Note.Slot != slot;
                });
                const int low = begin->Note.Pitch, high = (end - 1)->Note.Pitch;
                // 主旋律的短休止留给换气，长间奏仍允许伴奏接入。
                const auto upcoming = std::lower_bound(melody.begin(), melody.end(), slot);
                if (upcoming != melody.begin() && upcoming != melody.end() && *upcoming != slot &&
                    *upcoming - *(upcoming - 1) <= size_t(phraseSlots))
                {
                    begin = end;
                    continue;
                }
                // 鼓位的显示高度不代表音高。同类鼓点冲突时仅比较力度。
                if (!drum)
                {
                    for (auto it = begin; it != end; ++it)
                    {
                        const auto role = it->Role;
                        const bool bass = role == PartRole::Bass;
                        it->Rank.second = strategy.Score(role, it->Note.Pitch, bass ? high : low,
                            bass ? low : high, it->Rank.second, it->LengthMs);
                    }
                }
                std::stable_sort(begin, end, [](const Candidate& a, const Candidate& b) { return a.Rank > b.Rank; });

                std::erase_if(active, [&](const Active& a) {
                    return static_cast<uint64_t>(plan.Notes[a.Index].HoldMs) <= elapsed(a.Index, slot);
                });
                for (auto it = begin; it != end; ++it)
                {
                    const auto& note = it->Note;
                    auto victim = std::find_if(active.begin(), active.end(), [&](const Active& a) {
                        return plan.Notes[a.Index].Key == note.Key;
                    });
                    if (victim == active.end() && int(active.size()) == limit)
                        victim = std::ranges::min_element(active, {}, [&](const Active& a) {
                            return std::pair{plan.Notes[a.Index].Slot == slot, a.Rank};
                        });
                    if (victim != active.end())
                    {
                        auto& old = plan.Notes[victim->Index];
                        if (old.Slot == slot || victim->Rank.first > it->Rank.first)
                            continue;
                        const int ms = int(elapsed(victim->Index, slot));
                        old.HoldMs = ms > plan.TapMs ? ms : 0;
                        active.erase(victim);
                    }
                    active.push_back({plan.Notes.size(), it->Rank});
                    plan.Notes.push_back(note);
                    const bool isMelody = !drum && it->Rank.first == Priority(PartRole::Melody);
                    report.WrittenMelodyCount += isMelody;
                    if (smooth) original.push_back({it->Original, isMelody});
                    report.OctaveChanges += it->OctaveChanged;
                    report.SemitoneChanges += it->Adjusted;
                }
                begin = end;
            }
            report.WrittenNoteCount = plan.Notes.size();
            if (smooth) SmoothLine(plan, original, *smooth);
            report.DroppedNoteCount = report.SelectedNoteCount - plan.Notes.size();
        }
    }

    std::string Arrange(const MidiSong& song, const MidiToParamOptions& options, ParamPlan& plan)
    {
        plan = {};
        // 格式 2 没有共享速度表，用首轨确定输出格速，各音符仍用所属轨道换算。
        const auto& initial = song.TempoFor(0);
        if (song.Notes.empty() || !initial.IsValid())
            return "请先导入有音符的 MIDI 或音频";
        const auto* profile = Instrument::Find(options.Instrument);
        const bool drum = options.Instrument == MI_WINDFEATHER_DRUM;
        const auto* strategy = Strategies::Find(options.Instrument);
        if (!profile || !strategy) return "未知乐器";
        if (!drum && !profile->DefaultLayout()) return strategy->Unavailable();
        const auto pads = profile->DrumKeys();
        if (drum && (!options.DrumEnabled || (pads.size() != 4 && pads.size() != 8)))
            return "请先在游戏内切到左右八键的手动模式，再启用手动八键";
        const auto* layout = options.LayoutKeys ? profile->FindLayout(options.LayoutKeys) : profile->DefaultLayout();
        if (!drum && (!layout || !layout->NominalRange()))
            return "该乐器不支持所选键数";
        const int limit = options.Polyphony ? options.Polyphony : drum ? 2 : profile->SuggestedPolyphony.value_or(1);
        const int divisions = options.GridDivisionsPerQuarter;
        if (limit < 1 || limit > (drum ? 4 : int(layout->RowC.size() * layout->Scale.size())) ||
            divisions < 1 || divisions > 16 || options.SlotsPerRecord < 1 || options.SlotsPerRecord > 64 ||
            options.RecordsPerSection < 1 || options.ActionDurationMs < 1 ||
            options.Transpose.value_or(0) < -12 || options.Transpose > 12 ||
            options.Octave.value_or(0) < -10 || options.Octave > 10)
            return "请检查量化、复音、移调及谱面设置";

        const bool preset = drum && options.DrumBpm != 0;
        const auto ppqn = song.TimeDivision.TicksPerQuarterNote;
        if (preset && (song.TimeDivision.Mode != MidiTimeDivisionMode::PPQN || !ppqn ||
                       options.DrumBpm < 30 || options.DrumBpm > 300))
            return "固定鼓速需要按拍计时的 MIDI 和 30 至 300 BPM";
        const int bpm = preset ? options.DrumBpm * divisions : Quantizer::ResolveBpm(initial, options.OutputBpm, divisions);
        if (bpm <= 0 || bpm > 60000)
            return "谱面格速超出可用范围";
        const Quantizer grid(bpm);
        constexpr uint64_t MaxSlots = 1000000;
        constexpr uint64_t MaxUs = uint64_t(std::numeric_limits<int>::max()) * 1000;
        if (song.DurationMicroseconds > MaxUs || grid.SlotCount(song.DurationMicroseconds) > MaxSlots)
            return "曲目过长，请缩短 MIDI 或降低量化精度";

        using Id = std::pair<size_t, int>;
        std::map<Id, Voice> voices;
        if (options.Parts)
            for (const auto& part : *options.Parts)
                voices.emplace(Id{part.Track, part.Channel}, Voice{part});
        std::vector<std::pair<const MidiNote*, Voice*>> selected;
        for (const auto& note : song.Notes)
        {
            if (drum ? note.Channel != 9 : (!options.IncludePercussion && note.Channel == 9)) continue;
            const Id key{note.TrackIndex, note.Channel};
            if (!options.Parts)
            {
                const auto& tracks = options.IncludedTracks;
                if (!tracks.empty() && std::ranges::find(tracks, key.first) == tracks.end()) continue;
                voices.try_emplace(key, Voice{{key.first, key.second, PartRole::Accompaniment, voices.size()}});
            }
            const auto it = voices.find(key);
            if (it == voices.end()) continue;
            if (note.Pitch > 127 || note.Channel > 15 || note.EndTick < note.StartTick ||
                (!song.TrackTempos.empty() && key.first >= song.TrackTempos.size()) || !song.TempoFor(key.first).IsValid())
                return "MIDI 音符或速度表无效";
            ++it->second.Histogram[note.Pitch];
            selected.emplace_back(&note, &it->second);
        }
        if (selected.empty()) return drum ? "请导入并勾选鼓轨或音频节奏声部" : "请至少选择一个有音符的声部";

        const Instrument::InstrumentLayout empty{};
        const Instrument::InstrumentMapper mapper(layout ? *layout : empty);
        const auto range = drum ? Instrument::Range{} : *layout->NominalRange();
        auto& report = plan.Report;
        report.SourceNoteCount = song.Notes.size();
        report.SelectedNoteCount = selected.size();
        report.OutputBpm = bpm;
        report.Transpose = drum ? 0 : ChooseKey(voices, mapper, range, options);
        if (strategy->Id == MI_HARP && !options.Transpose && options.Accidentals == Semitone::Smart &&
            song.TrackTempos.empty())
        {
            std::vector<Strategies::PitchSample> samples;
            samples.reserve(selected.size());
            for (const auto& item : selected)
                samples.push_back({initial.TickToMicroseconds(item.first->StartTick), item.first->Pitch});
            strategy->DetectChange(samples, report);
        }
        const int slotMs = 60000 / bpm;
        plan.TapMs = std::min(strategy->Tap(options.ActionDurationMs), slotMs - std::min(slotMs / 3, profile->ReleaseGapMs));
        const bool sustain = options.Sustain && profile->HasAction("Hold");
        std::vector<Candidate> events;
        events.reserve(selected.size());
        for (auto [note, voice] : selected)
        {
            const auto& tempo = song.TempoFor(note->TrackIndex);
            const auto start = tempo.TickToMicroseconds(note->StartTick);
            const auto slot = preset ? std::round(double(note->StartTick) * divisions / ppqn) : double(grid.SlotIndex(start));
            if (slot >= MaxSlots) return "音符时间超出谱面范围";
            if (drum)
            {
                const int pad = Strategies::WindfeatherDrum::Pad(note->Pitch);
                if (pad < 0) continue;
                events.push_back({{size_t(slot), pads[pad], DrumLane(pad), 0, voice->Choice.Index},
                                  {pad < 2 ? 2 : 1, note->Velocity}, false, false});
                continue;
            }
            report.MelodyCount += voice->Choice.Role == PartRole::Melody;
            const int shift = report.FinalTranspose && start/1000 >= report.ChangeMs ?
                *report.FinalTranspose : report.Transpose;
            const int target = note->Pitch + shift + 12 * voice->Octave;
            int pitch = target;
            if (!mapper.HasPitchClass(target))
            {
                if (options.Accidentals == Semitone::Strict)
                    return "严格模式下仍有半音无法演奏，请调整移调或半音策略";
                if (options.Accidentals == Semitone::Drop) continue;
                pitch = Approximate(target, *voice, options.Accidentals);
            }
            voice->Previous = target;
            voice->PreviousMapped = pitch;
            const bool adjusted = pitch != target;
            const int unfolded = pitch;
            if (options.FoldOctaves)
            {
                while (pitch < range.Min) pitch += 12;
                while (pitch > range.Max) pitch -= 12;
            }
            const auto key = mapper.Key(pitch);
            if (!key) continue;

            // 弓弦和管乐按实际抬键收音，钢琴的延音踏板不应让这些声部一直占键。
            const bool release = strategy->FollowKeyRelease && note->KeyReleaseTick > note->StartTick &&
                                  note->KeyReleaseTick < note->EndTick;
            const auto end = tempo.TickToMicroseconds(release ? note->KeyReleaseTick : note->EndTick);
            if (end < start || end > MaxUs)
                return "音符时间超出谱面范围";
            const int ms = int((end - start + 500) / 1000);
            const int hold = sustain && ms > plan.TapMs ? ms : 0;
            const auto rank = std::pair{Priority(voice->Choice.Role), int(note->Velocity)};
            events.push_back({{size_t(slot), key, pitch, hold, voice->Choice.Index},
                              rank, pitch - unfolded + 12 * voice->Octave != 0, adjusted,
                              unfolded - 12 * voice->Octave, ms, voice->Choice.Role});
        }
        const bool solo = limit == 1 && strategy->RestBeats > 0;
        const auto mapped = events.size();
        strategy->Prepare(events, options, bpm, limit);
        if (drum) ShortenBusyRolls(events, pads, bpm);
        Reduce(events, limit, plan, solo && options.FoldOctaves && !options.Octave ? layout : nullptr,
               solo ? strategy->RestBeats * divisions : 0, drum, *strategy);
        if (drum) AssignDrumHands(plan, pads);
        report.ReducedNotes = mapped - plan.Notes.size();
        strategy->Finalize(plan, options);
        Articulate(plan, *profile, limit, options);
        if (plan.Notes.empty()) return drum ? "鼓轨中没有可映射的打击乐音符" :
                                              "没有可演奏的音符，请调整移调、半音或音域设置";

        // 播放器按完整记录计时。保留前奏和尾部休止，并为最后一个长按留足时间。
        size_t slots = size_t(grid.SlotCount(song.DurationMicroseconds));
        if (preset)
        {
            const double beats = std::ceil(double(song.EndTick) * divisions / ppqn);
            if (beats > MaxSlots) return "鼓谱过长，请降低量化精度";
            slots = size_t(beats);
        }
        for (const auto& note : plan.Notes)
            slots = std::max(slots, note.Slot + size_t(grid.SlotCount((note.HoldMs ? note.HoldMs : plan.TapMs) * 1000ULL)));
        report.RecordCount = (slots + options.SlotsPerRecord - 1) / options.SlotsPerRecord;
        report.SectionCount = (report.RecordCount + options.RecordsPerSection - 1) / options.RecordsPerSection;
        plan.SlotCount = report.RecordCount * options.SlotsPerRecord;
        report.DurationMilliseconds = (plan.SlotCount * 60000ULL + bpm - 1) / bpm;
        if (plan.SlotCount > MaxSlots || report.DurationMilliseconds > MaxUs / 1000)
        {
            plan = {};
            return "生成的琴谱过长，请缩短 MIDI 或降低量化精度";
        }
        return {};
    }
}
