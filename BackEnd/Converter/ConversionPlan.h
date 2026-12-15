#pragma once

#include "Instrument/InstrumentProfile.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Interpreter
{
    enum class PartRole
    {
        Accompaniment,
        Melody,
        Bass
    };
    enum class Semitone
    {
        Smart,
        Down,
        Up,
        Drop,
        Strict
    };

    struct PartChoice
    {
        std::size_t Track;
        int Channel;
        PartRole Role;
        std::size_t Index; // 对应工坊中的声部颜色
    };

    // 将语义化MIDI转换成WarmNote param时使用的策略。
    struct MidiToParamOptions
    {
        std::string SongName;
        int Instrument = MI_HARP;
        int OutputBpm = 0;               // 每分钟格数。0 表示按初始速度和量化精度计算。
        int GridDivisionsPerQuarter = 4; // 每个四分音符的格数，默认十六分音符。
        int SlotsPerRecord = 4;
        int RecordsPerSection = 16;
        int ActionDurationMs = 80;
        bool IncludePercussion = false;               // 默认忽略MIDI第10通道的打击乐音符。
        std::vector<std::size_t> IncludedTracks;      // 为空时转换所有包含音符的轨道。
        std::optional<std::vector<PartChoice>> Parts; // 工坊提供精确选择，空列表表示全未选。
        std::size_t LayoutKeys = 0;                   // 0 使用乐器的默认布局
        std::optional<int> Transpose;                 // 半音，未指定时整曲自动选择
        std::optional<int> Octave;                    // 未指定时分别优化各声部
        Semitone Accidentals = Semitone::Smart;
        int Polyphony = 0; // 0 使用乐器配置的建议复音
        bool FoldOctaves = true;
        bool Sustain = true;
        bool FluteTremolo = false; // 仅单声部横笛的长音，默认关闭
        bool DrumEnabled = false;  // 确认已切到手动鼓位后才导出
        int DrumBpm = 0;           // 0 沿用原曲，其他值按四分音符重新定速
    };

    // 返回本次转换的统计信息，方便调用方判断自动改编造成的损失。
    struct MidiToParamReport
    {
        int OutputBpm = 0;
        std::size_t SectionCount = 0;
        std::size_t RecordCount = 0;
        std::size_t SourceNoteCount = 0;
        std::size_t SelectedNoteCount = 0;
        std::size_t MelodyCount = 0;
        std::size_t WrittenMelodyCount = 0;
        std::size_t WrittenNoteCount = 0;
        std::size_t DroppedNoteCount = 0;
        std::size_t OctaveChanges = 0;
        std::size_t SemitoneChanges = 0;
        std::size_t ReducedNotes = 0;
        std::size_t HeldNotes = 0;
        std::size_t TremoloNotes = 0;
        std::size_t ShortenedNotes = 0;
        int Transpose = 0;
        std::optional<int> FinalTranspose; // 竖琴智能移调检测到的后段移调值
        std::uint64_t ChangeMs = 0;
        std::uint64_t DurationMilliseconds = 0;
    };

    struct ArrangedNote
    {
        std::size_t Slot;
        char Key;
        int Pitch;
        int HoldMs; // 0 表示按 meta 的时长短按
        std::size_t Part;
        bool Tremolo = false;
        std::size_t SourceIndex = 0; // 原曲音符索引，供适配度评估追踪删音和音程。不会写入谱面。
    };

    struct ParamPlan
    {
        MidiToParamReport Report;
        std::vector<ArrangedNote> Notes;
        std::size_t SlotCount = 0;
        int TapMs = 0;
    };
}
