#pragma once

#include "MidiBytes.h"
#include "MidiFile.h"

namespace Interpreter
{
    struct MidiWriteOptions
    {
        bool UseRunningStatus = false; // 默认写出完整状态字节，优先保证可读性和兼容性。
    };

    // 将MidiFile原始事件模型重新编码为Standard MIDI File。
    class MidiFileWriter
    {
      public:
        [[nodiscard]] int Save(const std::filesystem::path& path, const MidiFile& midi_file,
                               const MidiWriteOptions& options = {});
        [[nodiscard]] const MidiError& GetLastError() const;

      private:
        [[nodiscard]] int WriteHeader(MidiByteWriter& writer, const MidiFile& midi_file);
        [[nodiscard]] int WriteTrack(MidiByteWriter& writer, const MidiTrack& track);
        [[nodiscard]] int WriteEvent(MidiByteWriter& writer, const MidiEvent& event, std::uint8_t& running_status);
        void SetError(MidiErrorCode code, const std::string& message);

        MidiWriteOptions Options;
        MidiError LastError;
        std::filesystem::path CurrentPath;
    };
}
