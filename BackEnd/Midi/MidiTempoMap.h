#pragma once

#include "MidiFile.h"

namespace Interpreter
{
    inline constexpr std::uint32_t DEFAULT_TEMPO = 500000;
    std::uint64_t SaturatingRoundToUInt64(long double value);

    // MIDI速度事件使用“每个四分音符的微秒数”，避免过早换算为整数BPM。
    struct MidiTempoEvent
    {
        std::uint64_t AbsoluteTick = 0;
        std::uint32_t MicrosecondsPerQuarterNote = 500000;
    };

    // 一个速度区间的起点，用于把任意Tick换算为绝对微秒。
    struct MidiTempoSegment
    {
        std::uint64_t StartTick = 0;
        std::uint64_t StartMicroseconds = 0;
        std::uint32_t MicrosecondsPerQuarterNote = 500000;
    };

    // 将离散Tempo事件预计算成可快速查询的速度区间。
    class MidiTempoMap
    {
      public:
        [[nodiscard]] int Build(const MidiTimeDivision& time_division, const std::vector<MidiTempoEvent>& tempo_events);
        [[nodiscard]] std::uint64_t TickToMicroseconds(std::uint64_t absolute_tick) const;
        [[nodiscard]] const std::vector<MidiTempoSegment>& GetSegments() const;
        [[nodiscard]] bool IsValid() const;
        void Clear();

      private:
        MidiTimeDivision TimeDivision;
        std::vector<MidiTempoSegment> Segments;
        bool Valid = false;
    };
}
