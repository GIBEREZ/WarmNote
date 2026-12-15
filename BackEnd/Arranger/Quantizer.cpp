#include "Quantizer.h"

#include <algorithm>
#include <cmath>

namespace Arranger
{
    int Quantizer::ResolveBpm(const Interpreter::MidiTempoMap& tempo_map, int output_bpm, int divisions)
    {
        if (output_bpm != 0) return output_bpm;

        const auto& segments = tempo_map.GetSegments();
        const auto initial_tempo =
            segments.empty() ? Interpreter::DEFAULT_TEMPO : segments.front().MicrosecondsPerQuarterNote;
        const long double quarter_bpm = 60000000.0L / initial_tempo;
        return static_cast<int>(std::llround(quarter_bpm * divisions));
    }

    Quantizer::Quantizer(int bpm) : SlotsPerMinute(std::max(1, bpm))
    {
    }

    std::uint64_t Quantizer::SlotCount(std::uint64_t duration_microseconds) const
    {
        // 先乘后除，避免整格时长因浮点舍入多出一格。
        return std::max<std::uint64_t>(
            1, Interpreter::SaturatingRoundToUInt64(
                   std::ceil(static_cast<long double>(duration_microseconds) * SlotsPerMinute / 60000000)));
    }

    std::uint64_t Quantizer::SlotIndex(std::uint64_t note_microseconds) const
    {
        return Interpreter::SaturatingRoundToUInt64(static_cast<long double>(note_microseconds) * SlotsPerMinute /
                                                    60000000);
    }
}
