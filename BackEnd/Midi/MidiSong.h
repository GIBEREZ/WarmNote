#pragma once

#include "MidiTempoMap.h"

namespace Interpreter
{
    // 拍号事件中的Denominator保存已经解码后的实际分母，例如4或8。
    struct MidiTimeSignatureEvent
    {
        std::uint64_t AbsoluteTick = 0;
        std::uint8_t Numerator = 4;
        std::uint16_t Denominator = 4;
        std::uint8_t ClocksPerMetronome = 24;
        std::uint8_t Notated32ndNotesPerQuarter = 8;
    };

    // 调号事件。SharpsOrFlats范围为-7至7，负数表示降号，正数表示升号。
    struct MidiKeySignatureEvent
    {
        std::uint64_t AbsoluteTick = 0;
        std::int8_t SharpsOrFlats = 0;
        bool Minor = false;
    };

    // 配对NoteOn与NoteOff后得到的完整音符。
    struct MidiNote
    {
        std::size_t TrackIndex = 0;
        std::uint8_t Channel = 0;
        std::uint8_t Pitch = 0;
        std::uint8_t Velocity = 0;
        std::uint8_t ReleaseVelocity = 0;
        std::uint64_t StartTick = 0;
        std::uint64_t KeyReleaseTick = 0;
        std::uint64_t EndTick = 0; // 应用延音踏板后真正结束发声的时间。
    };

    // MidiSong是供选轨、量化和乐器映射使用的语义模型。
    struct MidiSong
    {
        MidiFormat Format = MidiFormat::SingleTrack;
        MidiTimeDivision TimeDivision;
        MidiTempoMap TempoMap;
        // 格式 2 的独立序列各用自己的速度表。预览时零点对齐，时长取最长序列。
        std::vector<MidiTempoMap> TrackTempos;
        std::uint64_t DurationMicroseconds = 0;
        std::vector<MidiTimeSignatureEvent> TimeSignatures;
        std::vector<MidiKeySignatureEvent> KeySignatures;
        std::vector<MidiNote> Notes;
        std::vector<std::string> TrackNames;
        std::uint64_t EndTick = 0;

        [[nodiscard]] const MidiTempoMap& TempoFor(std::size_t track) const
        {
            return TrackTempos.empty() ? TempoMap : TrackTempos.at(track);
        }
    };
}
