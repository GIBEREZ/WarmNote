#pragma once

#include "Midi/MidiTempoMap.h"

namespace Arranger
{
    // 保留现有固定网格规则。总时长向上取整，起音时间取最近的格。
    class Quantizer
    {
      public:
        static int ResolveBpm(const Interpreter::MidiTempoMap& tempo_map, int output_bpm, int divisions);

        explicit Quantizer(int bpm);
        [[nodiscard]] std::uint64_t SlotCount(std::uint64_t duration_microseconds) const;
        [[nodiscard]] std::uint64_t SlotIndex(std::uint64_t note_microseconds) const;

      private:
        int SlotsPerMinute;
    };
}
