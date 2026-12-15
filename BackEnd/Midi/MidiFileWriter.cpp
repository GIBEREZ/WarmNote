#include "MidiFileWriter.h"

#include <fstream>
#include <limits>
#include <system_error>

namespace Interpreter
{
    int MidiFileWriter::Save(const std::filesystem::path& path, const MidiFile& midi_file,
                             const MidiWriteOptions& options)
    {
        LastError = {};
        CurrentPath = path;
        Options = options;
        if (path.empty() || midi_file.Tracks.empty() ||
            midi_file.Tracks.size() > std::numeric_limits<std::uint16_t>::max())
        {
            SetError(MidiErrorCode::InvalidArgument, "MIDI输出路径或轨道数量无效。");
            return -1;
        }

        MidiByteWriter writer;
        if (WriteHeader(writer, midi_file) != 0)
        {
            return -1;
        }
        for (const MidiTrack& track : midi_file.Tracks)
        {
            if (WriteTrack(writer, track) != 0)
            {
                return -1;
            }
        }

        std::error_code directory_error;
        if (!path.parent_path().empty())
        {
            std::filesystem::create_directories(path.parent_path(), directory_error);
        }
        if (directory_error)
        {
            SetError(MidiErrorCode::FileWriteFailed, "无法创建MIDI输出目录。");
            return -1;
        }

        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        if (!file.is_open())
        {
            SetError(MidiErrorCode::FileOpenFailed, "无法创建MIDI输出文件。");
            return -1;
        }
        const std::vector<std::uint8_t>& data = writer.GetData();
        file.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        if (!file)
        {
            SetError(MidiErrorCode::FileWriteFailed, "写入MIDI输出文件失败。");
            return -1;
        }
        return 0;
    }

    const MidiError& MidiFileWriter::GetLastError() const
    {
        return LastError;
    }

    int MidiFileWriter::WriteHeader(MidiByteWriter& writer, const MidiFile& midi_file)
    {
        const std::uint16_t format = static_cast<std::uint16_t>(midi_file.Format);
        if (format > 2 || midi_file.Tracks.empty() ||
            midi_file.Tracks.size() > std::numeric_limits<std::uint16_t>::max() ||
            (format == 0 && midi_file.Tracks.size() != 1))
        {
            SetError(MidiErrorCode::UnsupportedFormat, "无法写出当前MIDI格式与轨道组合。");
            return -1;
        }

        std::uint16_t division = 0;
        if (midi_file.TimeDivision.Mode == MidiTimeDivisionMode::PPQN)
        {
            if (midi_file.TimeDivision.TicksPerQuarterNote == 0 || midi_file.TimeDivision.TicksPerQuarterNote > 0x7FFF)
            {
                SetError(MidiErrorCode::InvalidTimeDivision, "无法写出当前PPQN时间基准。");
                return -1;
            }
            division = midi_file.TimeDivision.TicksPerQuarterNote;
        }
        else
        {
            const int frames_per_second = midi_file.TimeDivision.FramesPerSecond;
            if ((frames_per_second != 24 && frames_per_second != 25 && frames_per_second != 29 &&
                 frames_per_second != 30) ||
                midi_file.TimeDivision.TicksPerFrame == 0)
            {
                SetError(MidiErrorCode::InvalidTimeDivision, "无法写出当前SMPTE时间基准。");
                return -1;
            }
            const std::int8_t smpte_code = static_cast<std::int8_t>(-frames_per_second);
            division =
                static_cast<std::uint16_t>((static_cast<std::uint16_t>(static_cast<std::uint8_t>(smpte_code)) << 8) |
                                           midi_file.TimeDivision.TicksPerFrame);
        }

        writer.WriteBytes(MIDI_HEADER_ID);
        writer.WriteBigEndianUInt32(6);
        writer.WriteBigEndianUInt16(format);
        writer.WriteBigEndianUInt16(static_cast<std::uint16_t>(midi_file.Tracks.size()));
        writer.WriteBigEndianUInt16(division);
        return 0;
    }

    int MidiFileWriter::WriteTrack(MidiByteWriter& writer, const MidiTrack& track)
    {
        MidiByteWriter track_writer;
        std::uint8_t running_status = 0;
        bool has_end_of_track = false;
        for (const MidiEvent& event : track.Events)
        {
            if (WriteEvent(track_writer, event, running_status) != 0)
            {
                return -1;
            }
            const auto* meta = std::get_if<MidiMetaEvent>(&event.Data);
            has_end_of_track = has_end_of_track || (meta != nullptr && meta->Type == 0x2F);
        }
        if (!has_end_of_track)
        {
            track_writer.WriteUInt8(0);
            track_writer.WriteUInt8(0xFF);
            track_writer.WriteUInt8(0x2F);
            track_writer.WriteUInt8(0);
        }

        const std::vector<std::uint8_t>& track_data = track_writer.GetData();
        if (track_data.size() > std::numeric_limits<std::uint32_t>::max())
        {
            SetError(MidiErrorCode::FileTooLarge, "单条MIDI轨道超过32位区块长度。");
            return -1;
        }
        writer.WriteBytes(MIDI_TRACK_ID);
        writer.WriteBigEndianUInt32(static_cast<std::uint32_t>(track_data.size()));
        writer.WriteBytes(track_data);
        return 0;
    }

    int MidiFileWriter::WriteEvent(MidiByteWriter& writer, const MidiEvent& event, std::uint8_t& running_status)
    {
        if (writer.WriteVariableLengthQuantity(event.DeltaTick) != 0)
        {
            SetError(MidiErrorCode::InvalidVariableLengthQuantity, "事件Delta Tick超出SMF VLQ范围。");
            return -1;
        }

        if (const auto* channel_event = std::get_if<MidiChannelEvent>(&event.Data))
        {
            const std::uint8_t message_type = static_cast<std::uint8_t>(channel_event->MessageType);
            const std::uint8_t expected_size = message_type == 0xC0 || message_type == 0xD0 ? 1 : 2;
            if (message_type < 0x80 || message_type > 0xE0 || channel_event->Channel > 15 ||
                channel_event->DataSize != expected_size)
            {
                SetError(MidiErrorCode::InvalidEventData, "通道事件类型、通道或数据长度无效。");
                return -1;
            }
            for (std::size_t index = 0; index < channel_event->DataSize; ++index)
            {
                if (channel_event->Data[index] >= 0x80)
                {
                    SetError(MidiErrorCode::InvalidEventData, "通道事件数据字节超出0至127。");
                    return -1;
                }
            }

            const std::uint8_t status = message_type | channel_event->Channel;
            if (!Options.UseRunningStatus || running_status != status)
            {
                writer.WriteUInt8(status);
            }
            running_status = status;
            for (std::size_t index = 0; index < channel_event->DataSize; ++index)
            {
                writer.WriteUInt8(channel_event->Data[index]);
            }
            return 0;
        }

        running_status = 0;
        if (const auto* meta_event = std::get_if<MidiMetaEvent>(&event.Data))
        {
            if (meta_event->Data.size() > MAX_VLQ_VALUE)
            {
                SetError(MidiErrorCode::InvalidEventData, "Meta事件载荷超过SMF VLQ范围。");
                return -1;
            }
            writer.WriteUInt8(0xFF);
            writer.WriteUInt8(meta_event->Type);
            if (writer.WriteVariableLengthQuantity(static_cast<std::uint32_t>(meta_event->Data.size())) != 0)
            {
                SetError(MidiErrorCode::InvalidVariableLengthQuantity, "Meta事件长度无法编码。");
                return -1;
            }
            writer.WriteBytes(meta_event->Data);
            return 0;
        }

        const auto* system_event = std::get_if<MidiSysExEvent>(&event.Data);
        if (system_event == nullptr || system_event->Data.size() > MAX_VLQ_VALUE)
        {
            SetError(MidiErrorCode::InvalidEventData, "SysEx事件载荷无效。");
            return -1;
        }
        writer.WriteUInt8(static_cast<std::uint8_t>(system_event->Type));
        if (writer.WriteVariableLengthQuantity(static_cast<std::uint32_t>(system_event->Data.size())) != 0)
        {
            SetError(MidiErrorCode::InvalidVariableLengthQuantity, "SysEx事件长度无法编码。");
            return -1;
        }
        writer.WriteBytes(system_event->Data);
        return 0;
    }

    void MidiFileWriter::SetError(const MidiErrorCode code, const std::string& message)
    {
        LastError.Code = code;
        LastError.Path = CurrentPath;
        LastError.ByteOffset = 0;
        LastError.TrackIndex.reset();
        LastError.Message = message;
    }
}
