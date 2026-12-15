#include "MidiTempoMap.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Interpreter
{
    std::uint64_t SaturatingRoundToUInt64(const long double value)
    {
        if (value <= 0.0L)
        {
            return 0;
        }

        const long double maximum = static_cast<long double>(std::numeric_limits<std::uint64_t>::max());
        if (value >= maximum)
        {
            return std::numeric_limits<std::uint64_t>::max();
        }

        return static_cast<std::uint64_t>(std::llround(value));
    }

    int MidiTempoMap::Build(const MidiTimeDivision& time_division, const std::vector<MidiTempoEvent>& tempo_events)
    {
        Clear();
        TimeDivision = time_division;
        if (time_division.Mode == MidiTimeDivisionMode::PPQN)
        {
            if (time_division.TicksPerQuarterNote == 0)
            {
                return -1;
            }

            std::vector<MidiTempoEvent> sorted_events = tempo_events;
            std::stable_sort(sorted_events.begin(), sorted_events.end(),
                             [](const MidiTempoEvent& left, const MidiTempoEvent& right)
                             { return left.AbsoluteTick < right.AbsoluteTick; });

            std::vector<MidiTempoEvent> normalized_events;
            normalized_events.reserve(sorted_events.size() + 1);
            for (const MidiTempoEvent& event : sorted_events)
            {
                if (event.MicrosecondsPerQuarterNote == 0)
                {
                    return -1;
                }
                if (!normalized_events.empty() && normalized_events.back().AbsoluteTick == event.AbsoluteTick)
                {
                    normalized_events.back() = event;
                }
                else
                {
                    normalized_events.push_back(event);
                }
            }
            if (normalized_events.empty() || normalized_events.front().AbsoluteTick != 0)
            {
                normalized_events.insert(normalized_events.begin(), MidiTempoEvent{0, DEFAULT_TEMPO});
            }

            std::uint64_t current_tick = 0;
            std::uint64_t current_microseconds = 0;
            std::uint32_t current_tempo = DEFAULT_TEMPO;
            for (const MidiTempoEvent& event : normalized_events)
            {
                const std::uint64_t elapsed_tick = event.AbsoluteTick - current_tick;
                const long double elapsed_microseconds =
                    static_cast<long double>(elapsed_tick) * current_tempo / time_division.TicksPerQuarterNote;
                const std::uint64_t rounded_elapsed = SaturatingRoundToUInt64(elapsed_microseconds);
                if (rounded_elapsed > std::numeric_limits<std::uint64_t>::max() - current_microseconds)
                {
                    return -1;
                }
                current_microseconds += rounded_elapsed;
                current_tick = event.AbsoluteTick;
                current_tempo = event.MicrosecondsPerQuarterNote;
                Segments.push_back(MidiTempoSegment{current_tick, current_microseconds, current_tempo});
            }

            Valid = true;
            return 0;
        }

        if (time_division.FramesPerSecond == 0 || time_division.TicksPerFrame == 0)
        {
            return -1;
        }
        Segments.push_back(MidiTempoSegment{});
        Valid = true;
        return 0;
    }

    std::uint64_t MidiTempoMap::TickToMicroseconds(const std::uint64_t absolute_tick) const
    {
        if (!Valid)
        {
            return 0;
        }

        if (TimeDivision.Mode == MidiTimeDivisionMode::SMPTE)
        {
            const long double frames_per_second =
                TimeDivision.FramesPerSecond == 29 ? 30000.0L / 1001.0L : TimeDivision.FramesPerSecond;
            const long double ticks_per_second = frames_per_second * TimeDivision.TicksPerFrame;
            return SaturatingRoundToUInt64(static_cast<long double>(absolute_tick) * 1000000.0L / ticks_per_second);
        }

        const auto position = std::upper_bound(Segments.begin(), Segments.end(), absolute_tick,
                                               [](const std::uint64_t tick, const MidiTempoSegment& segment)
                                               { return tick < segment.StartTick; });
        const MidiTempoSegment& segment = position == Segments.begin() ? Segments.front() : *std::prev(position);
        const std::uint64_t elapsed_tick = absolute_tick - segment.StartTick;
        const long double elapsed_microseconds = static_cast<long double>(elapsed_tick) *
                                                 segment.MicrosecondsPerQuarterNote / TimeDivision.TicksPerQuarterNote;
        const std::uint64_t rounded_elapsed = SaturatingRoundToUInt64(elapsed_microseconds);
        if (rounded_elapsed > std::numeric_limits<std::uint64_t>::max() - segment.StartMicroseconds)
        {
            return std::numeric_limits<std::uint64_t>::max();
        }
        return segment.StartMicroseconds + rounded_elapsed;
    }

    const std::vector<MidiTempoSegment>& MidiTempoMap::GetSegments() const
    {
        return Segments;
    }

    bool MidiTempoMap::IsValid() const
    {
        return Valid;
    }

    void MidiTempoMap::Clear()
    {
        TimeDivision = {};
        Segments.clear();
        Valid = false;
    }
}
