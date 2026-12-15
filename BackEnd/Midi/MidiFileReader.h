#pragma once

#include "MidiBytes.h"
#include "MidiFile.h"

namespace Interpreter
{
    struct MidiReadOptions
    {
        bool Strict = true;                         // 严格模式遇到非标准数据立即失败。
        bool PreserveUnknownEvents = true;          // 保留当前解释器不认识的Meta与SysEx载荷。
        std::uint64_t MaxFileSizeBytes = 268435456; // 默认最多读取256 MiB。
        bool RecoverLastTrack = false;              // 工坊导入时兼容最后一轨少报长度或轨外尾数据。
    };

    // 把SMF二进制文件解析成不丢信息的MidiFile原始事件模型。
    class MidiFileReader
    {
      public:
        [[nodiscard]] int Load(const std::filesystem::path& path, MidiFile& midi_file,
                               const MidiReadOptions& options = {});
        [[nodiscard]] const MidiError& GetLastError() const;
        [[nodiscard]] bool RecoveredLastTrack() const { return Recovered; }

      private:
        [[nodiscard]] int ParseFile(std::span<const std::uint8_t> file_data, MidiFile& midi_file);
        [[nodiscard]] int ParseHeader(MidiByteReader& reader, MidiFile& midi_file);
        [[nodiscard]] int ParseTrack(MidiByteReader& reader, std::size_t track_index, MidiTrack& track);
        [[nodiscard]] int ParseEvent(MidiByteReader& reader, std::size_t track_index, std::size_t sequence_index,
                                     std::uint64_t& absolute_tick, std::uint8_t& running_status, MidiEvent& event);
        void SetError(MidiErrorCode code, std::size_t byte_offset, std::optional<std::size_t> track_index,
                      const std::string& message);

        MidiReadOptions Options;
        MidiError LastError;
        std::filesystem::path CurrentPath;
        std::size_t ExpectedTrackCount = 0;
        bool Recovered = false;
    };
}
