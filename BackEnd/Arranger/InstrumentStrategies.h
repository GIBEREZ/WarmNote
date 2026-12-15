#pragma once
#include "Converter/ConversionPlan.h"

#include <array>
#include <cmath>
#include <string_view>
#include <utility>

namespace Arranger::Strategies
{
    using Interpreter::PartRole;
    struct PitchSample
    {
        uint64_t TimeUs;
        int Pitch;
    };
    struct Candidate
    {
        Interpreter::ArrangedNote Note;
        std::pair<int, int> Rank;
        bool OctaveChanged, Adjusted;
        int Original = 0;
        int LengthMs = 0;
        PartRole Role = PartRole::Accompaniment;
    };

    // JSON 描述键位和默认复音。策略决定同一批音符如何取舍，不持有曲目状态。
    struct Strategy
    {
        int Id;
        int RestBeats; // 单声部时保留的乐句内休止
        bool FollowKeyRelease;
        explicit constexpr Strategy(int id, int beats = 0, bool release = false)
            : Id(id), RestBeats(beats), FollowKeyRelease(release)
        {
        }
        virtual ~Strategy() = default;
        virtual int Score(PartRole, int pitch, int low, int high, int velocity, int ms) const
        {
            return velocity + std::min(ms / 20, 50) + (pitch == high ? 400 : pitch == low ? 200 : 0);
        }
        virtual int Tap(int requested) const { return requested; }
        virtual void DetectChange(std::vector<PitchSample>&, Interpreter::MidiToParamReport&) const {}
        virtual void Prepare(std::vector<Candidate>&, const Interpreter::MidiToParamOptions&, int, int) const {}
        virtual void Finalize(Interpreter::ParamPlan&, const Interpreter::MidiToParamOptions&) const {}
        virtual const char* Unavailable() const { return "该乐器还没有可用的旋律键位"; }
    };

    struct Harp final : Strategy
    {
        Harp() : Strategy(MI_HARP) {}
        void DetectChange(std::vector<PitchSample>&, Interpreter::MidiToParamReport&) const override;
        int Tap(int ms) const override { return std::min(ms, 74); }
        int Score(PartRole role, int p, int lo, int hi, int v, int ms) const override
        {
            // 保留低音线，在伴奏和弦中优先保留根音一侧。
            return Strategy::Score(role, p, lo, hi, v, ms) + (role == PartRole::Accompaniment && p == lo ? 140 : 0);
        }
        void Prepare(std::vector<Candidate>&, const Interpreter::MidiToParamOptions&, int bpm,
                     int limit) const override;
        void Finalize(Interpreter::ParamPlan&, const Interpreter::MidiToParamOptions&) const override;
    };

    struct ElectricGuitar final : Strategy
    {
        ElectricGuitar() : Strategy(MI_ELECTRIC_GUITAR) {}
        int Score(PartRole role, int p, int lo, int hi, int v, int ms) const override
        {
            // 和弦优先保留低音与五度，避免高把位密集叠音。
            return Strategy::Score(role, p, lo, hi, v, ms) + (role != PartRole::Accompaniment ? 0
                                                              : p == lo                       ? 500
                                                              : (p - lo) % 12 == 7            ? 460
                                                                                              : 0);
        }
    };

    struct Pipa final : Strategy
    {
        Pipa() : Strategy(MI_PIPA) {}
        int Tap(int ms) const override { return std::min(ms, 60); }
        int Score(PartRole, int p, int lo, int hi, int v, int) const override
        {
            return v * 3 + (p == hi ? 220 : p == lo ? 100 : 0); // 突出弹拨重音
        }
    };

    struct Violin final : Strategy
    {
        Violin() : Strategy(MI_VIOLIN, 2, true) {}
        int Score(PartRole role, int p, int lo, int hi, int v, int ms) const override
        {
            return Strategy::Score(role, p, lo, hi, v, ms) + std::min(ms / 12, 100);
        }
    };
    struct Flute final : Strategy
    {
        Flute() : Strategy(MI_FLUTE, 2, true) {}
    };
    struct Lyre final : Strategy
    {
        Lyre() : Strategy(MI_LYRE) {}
        int Score(PartRole role, int p, int lo, int hi, int v, int ms) const override
        {
            return Strategy::Score(role, p, lo, hi, v, ms) + (role == PartRole::Accompaniment && p == lo ? 100 : 0);
        }
    };
    struct Suona final : Strategy
    {
        Suona() : Strategy(MI_SUONA, 3, true) {}
        int Score(PartRole, int p, int, int hi, int v, int ms) const override
        {
            return v * 2 + (p == hi ? 150 : 0) + std::min(ms / 15, 70);
        }
    };
    struct Xun final : Strategy
    {
        Xun() : Strategy(MI_XUN, 3, true) {}
        const char* Unavailable() const override { return "魂埙的 PC 音阶键位待核实，暂不能生成琴谱"; }
        int Score(PartRole, int p, int, int, int v, int ms) const override
        {
            return v + std::min(ms / 5, 180) - std::abs(p - 60);
        }
    };
    struct Harmonica final : Strategy
    {
        Harmonica() : Strategy(MI_HARMONICA, 2, true) {}
        int Score(PartRole role, int p, int lo, int hi, int v, int ms) const override
        {
            return Strategy::Score(role, p, lo, hi, v, ms) + (ms >= 140 ? 80 : 0);
        }
    };
    struct WindfeatherDrum final : Strategy
    {
        WindfeatherDrum() : Strategy(MI_WINDFEATHER_DRUM) {}
        // 鼓位只在卷帘中分行，没有旋律音高。
        static constexpr int Lane(int pad) { return 54 + pad * 5; }
        static int Pad(int pitch);
        static void ShortenBusyRolls(std::vector<Candidate>& events, std::string_view pads, int bpm);
        static void AssignHands(Interpreter::ParamPlan& plan, std::string_view pads);
    };
    struct Tambourine final : Strategy
    {
        Tambourine() : Strategy(MI_TAMBOURINE) {}
        const char* Unavailable() const override { return "铃鼓的 Tap / Shake 键位待核实，暂不能生成琴谱"; }
    };

    inline const Strategy* Find(int id)
    {
        static const Harp harp;
        static const ElectricGuitar guitar;
        static const Pipa pipa;
        static const Violin violin;
        static const Flute flute;
        static const Lyre lyre;
        static const Suona suona;
        static const Xun xun;
        static const Harmonica harmonica;
        static const WindfeatherDrum drum;
        static const Tambourine tambourine;
        static const Strategy* const all[]{&harp,  &guitar, &pipa,      &violin, &flute,     &lyre,
                                           &suona, &xun,    &harmonica, &drum,   &tambourine};
        for (const auto* item : all)
            if (item->Id == id) return item;
        return nullptr;
    }
}
