#pragma once

#include "Converter/ConversionPlan.h"
#include "Midi/MidiSong.h"

#include <filesystem>
#include <stop_token>
#include <string>

namespace BackEnd
{
    struct StudioPart
    {
        size_t Track;
        int Channel; // MIDI 原始通道 0 至 15，显示时加一。
        std::vector<size_t> Notes;
        bool Selected = true;
        Interpreter::PartRole Role = Interpreter::PartRole::Accompaniment;
        bool DrumSelected = true;
        [[nodiscard]] bool Enabled(bool drum) const { return drum ? Channel == 9 && DrumSelected : Selected; }
    };

    struct PreviewNote
    {
        double Start, End; // 秒
        int Pitch;
        size_t Part;
    };

    struct Studio
    {
        std::filesystem::path Source;
        Interpreter::MidiSong Midi;
        std::vector<StudioPart> Parts;
        bool RecoveredTail = false;
        bool AudioSource = false;
        int Grid = 4; // 每个四分音符的格数，0 表示仅预览原始起音，导出使用默认值。
        int Instrument = MI_HARP;
        Interpreter::MidiToParamOptions Settings;

        std::string Import(const std::filesystem::path& path, std::stop_token stop = {});
        void SelectInstrument(int id);
        [[nodiscard]] std::string Analyze(Interpreter::ParamPlan& plan) const;
        std::string Export(const std::filesystem::path& path, Interpreter::MidiToParamReport& report) const;
        int Bpm() const;
        int DurationMs() const;
        [[nodiscard]] std::vector<PreviewNote> Preview(bool original = false) const;
        // 将界面声部选择与通用参数合成一次编曲的输入。
        [[nodiscard]] Interpreter::MidiToParamOptions Options(Interpreter::MidiToParamOptions settings, int grid) const;
    };
}
