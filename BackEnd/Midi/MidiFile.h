#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace Interpreter
{
    inline constexpr std::array<std::uint8_t, 4> MIDI_HEADER_ID{'M', 'T', 'h', 'd'};
    inline constexpr std::array<std::uint8_t, 4> MIDI_TRACK_ID{'M', 'T', 'r', 'k'};

    // Standard MIDI File支持的文件组织形式。
    enum class MidiFormat : std::uint16_t
    {
        SingleTrack = 0,       // Format 0：所有事件保存在一条轨道中。
        SynchronousTracks = 1, // Format 1：多条轨道共享同一条时间线。
        IndependentTracks = 2  // Format 2：每条轨道都是独立序列。
    };

    // MIDI文件头中的时间基准类型。
    enum class MidiTimeDivisionMode
    {
        PPQN,  // 每个四分音符包含固定数量的Tick。
        SMPTE  // 使用每秒帧数和每帧Tick数表示绝对时间。
    };

    // MIDI通道消息状态字节的高四位。
    enum class MidiChannelMessageType : std::uint8_t
    {
        NoteOff = 0x80,
        NoteOn = 0x90,
        PolyphonicKeyPressure = 0xA0,
        ControlChange = 0xB0,
        ProgramChange = 0xC0,
        ChannelPressure = 0xD0,
        PitchBend = 0xE0
    };

    // 系统专有事件在Standard MIDI File中的两种状态字节。
    enum class MidiSysExType : std::uint8_t
    {
        Start = 0xF0,
        Escape = 0xF7
    };

    // 解释或写入MIDI文件时可能产生的错误。
    enum class MidiErrorCode
    {
        None,
        InvalidArgument,
        FileOpenFailed,
        FileReadFailed,
        FileWriteFailed,
        FileTooLarge,
        UnexpectedEndOfFile,
        InvalidHeaderChunk,
        InvalidHeaderLength,
        UnsupportedFormat,
        InvalidTrackChunk,
        InvalidTrackLength,
        InvalidTimeDivision,
        InvalidVariableLengthQuantity,
        InvalidRunningStatus,
        InvalidEventStatus,
        InvalidEventData,
        MissingEndOfTrack,
        IntegerOverflow,
        UnmatchedNoteOff,
        UnclosedNoteOn,
        UnsupportedOperation
    };

    // 保存PPQN或SMPTE时间基准；两种模式只使用各自对应的字段。
    struct MidiTimeDivision
    {
        MidiTimeDivisionMode Mode = MidiTimeDivisionMode::PPQN;
        std::uint16_t TicksPerQuarterNote = 0;
        std::uint8_t FramesPerSecond = 0;
        std::uint8_t TicksPerFrame = 0;
    };

    // MIDI通道事件。DataSize为1或2，数据字节本身必须位于0至127。
    struct MidiChannelEvent
    {
        MidiChannelMessageType MessageType = MidiChannelMessageType::NoteOff;
        std::uint8_t Channel = 0;
        std::array<std::uint8_t, 2> Data{};
        std::uint8_t DataSize = 0;
    };

    // Meta事件。未知类型同样保留原始数据，保证读取时不会丢失信息。
    struct MidiMetaEvent
    {
        std::uint8_t Type = 0;
        std::vector<std::uint8_t> Data;
    };

    // SysEx事件暂时不解释厂商数据，只保存状态类型和完整载荷。
    struct MidiSysExEvent
    {
        MidiSysExType Type = MidiSysExType::Start;
        std::vector<std::uint8_t> Data;
    };

    using MidiEventData = std::variant<MidiChannelEvent, MidiMetaEvent, MidiSysExEvent>;

    // 一条原始MIDI事件，同时保存文件中的相对时间和计算后的绝对时间。
    struct MidiEvent
    {
        std::uint32_t DeltaTick = 0;
        std::uint64_t AbsoluteTick = 0;
        std::size_t SequenceIndex = 0;
        MidiEventData Data;
    };

    // 一条MTrk轨道。事件顺序与原文件保持一致。
    struct MidiTrack
    {
        std::string Name;
        std::vector<MidiEvent> Events;
        bool HasEndOfTrack = false;
    };

    // MidiFile忠实表示SMF文件内容，不在这一层配对音符或执行乐器改编。
    struct MidiFile
    {
        std::filesystem::path Path;
        MidiFormat Format = MidiFormat::SingleTrack;
        MidiTimeDivision TimeDivision;
        std::vector<MidiTrack> Tracks;
    };

    // 失败位置使用文件字节偏移和可选轨道编号描述，方便定位损坏的MIDI。
    struct MidiError
    {
        MidiErrorCode Code = MidiErrorCode::None;
        std::filesystem::path Path;
        std::size_t ByteOffset = 0;
        std::optional<std::size_t> TrackIndex;
        std::string Message;
    };
}
