#include "SampleBank.h"

#include <cmath>

namespace Audio
{
    namespace
    {
        constexpr size_t FramesPerMs = SampleRate / 1000;
        constexpr size_t Block = 50 * FramesPerMs;
        constexpr size_t Fade = 45 * FramesPerMs;

        struct Voice
        {
            const Sample* Sound;
            size_t Begin, End, FocusEnd;
        };

        // 在循环边界处分块复制。拨弦保留整段自然尾音，持续音松键后做短淡出。
        void Add(const Voice& voice, size_t begin, size_t end, Frame* dest)
        {
            const auto& file = voice.Sound->File;
            while (begin < end)
            {
                auto pos = begin - voice.Begin;
                if (file.LoopEnd && pos >= file.LoopEnd)
                    pos = file.LoopStart + (pos - file.LoopStart) % (file.LoopEnd - file.LoopStart);
                const auto* src = voice.Sound->Pcm.data() + pos;
                const auto count = std::min(end - begin, (file.LoopEnd ? file.LoopEnd : voice.Sound->Pcm.size()) - pos);
                const size_t direct = file.LoopEnd ? std::min(count, std::max(begin, voice.End - Fade) - begin) : count;
                for (size_t i = 0; i < direct; ++i)
                {
                    dest[i].Left += src[i].Left;
                    dest[i].Right += src[i].Right;
                }
                for (size_t i = direct; i < count; ++i)
                {
                    const float gain = float(voice.End - begin - i) / Fade;
                    dest[i].Left += gain * src[i].Left;
                    dest[i].Right += gain * src[i].Right;
                }
                begin += count;
                dest += count;
            }
        }
    }

    bool Mix(const Bank& bank, const Interpreter::ParamPlan& plan, std::span<const Target> targets, MixStats& stats,
             std::stop_token stop, const Sink& sink)
    {
        stats = {};
        const auto bpm = plan.Report.OutputBpm;
        if (bpm <= 0 || plan.Notes.empty() || bank.empty()) return false;
        auto frame = [bpm](size_t slot) { return (slot * 60ULL * SampleRate + bpm / 2) / bpm; };
        size_t length = frame(plan.SlotCount);
        std::vector<Voice> voices;
        voices.reserve(plan.Notes.size());
        size_t attacks = 0;
        for (const auto& note : plan.Notes)
        {
            const auto* sound = Resolve(bank, note);
            if (!sound || stop.stop_requested()) return false; // 缺失采样时不播放残谱
            const size_t start = frame(note.Slot);
            if (!voices.empty() && start < voices.back().Begin) return false;
            const int hold = note.HoldMs ? note.HoldMs : plan.TapMs;
            const auto end = start + (sound->File.LoopEnd ? hold * FramesPerMs + Fade : sound->Pcm.size());
            length = std::max(length, end);
            auto focusEnd = start;
            if (note.SourceIndex < targets.size() && targets[note.SourceIndex].Lead)
            {
                const auto& tone = sound->Tone;
                const int wanted = std::max(40, targets[note.SourceIndex].DurationMs);
                const int audible = sound->File.LoopEnd ? hold : tone.AudibleMs;
                const double attack = std::min(1., double(std::min(wanted, audible)) / std::max(1, 2 * tone.AttackMs));
                stats.Articulation += attack * std::min(1., double(audible) / wanted);
                ++attacks;
                focusEnd = std::min(end, start + std::clamp(wanted, 40, 120) * FramesPerMs);
            }
            voices.push_back({sound, start, end, focusEnd});
        }
        if (attacks) stats.Articulation /= attacks;

        // 两条总线区分主音起音与同时发声的伴奏、前音余响，分窗比较实际混音能量。
        std::array<Frame, Block> direct{}, other{};
        size_t first = 0, windows = 0;
        for (size_t at = 0; at < length; at += Block)
        {
            if (stop.stop_requested()) return false;
            const size_t end = std::min(length, at + Block);
            direct.fill({});
            other.fill({});
            while (first < voices.size() && voices[first].End <= at)
                ++first;
            for (size_t v = first; v < voices.size() && voices[v].Begin < end; ++v)
            {
                const auto& voice = voices[v];
                const auto from = std::max(at, voice.Begin), to = std::min(end, voice.End);
                if (to <= from) continue;
                const auto split = std::clamp(voice.FocusEnd, from, to);
                Add(voice, from, split, direct.data() + (from - at));
                Add(voice, split, to, other.data() + (split - at));
            }
            float foreground = 0, background = 0;
            for (size_t i = 0; i < end - at; ++i)
            {
                const auto f = direct[i], b = other[i];
                // 同一窗内起音结束后的自身尾音不构成同步遮蔽。
                if (f.Left != 0 || f.Right != 0)
                {
                    foreground += f.Left * f.Left + f.Right * f.Right;
                    background += b.Left * b.Left + b.Right * b.Right;
                }
                direct[i] = {f.Left + b.Left, f.Right + b.Right};
                stats.Peak = std::max({stats.Peak, std::abs(direct[i].Left), std::abs(direct[i].Right)});
            }
            if (foreground > 1e-8f)
            {
                stats.Clarity += std::sqrt(foreground / (foreground + background));
                ++windows;
            }
            stats.Frames = end;
            if (sink && !sink({direct.data(), end - at})) return false;
        }
        if (windows) stats.Clarity /= windows;
        return stats.Peak > 0 && !stop.stop_requested();
    }
}
