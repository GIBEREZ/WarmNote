#include "MidiFileReader.h"

#include <algorithm>
#include <fstream>
#include <limits>
#include <system_error>
#include <utility>

#ifdef _WIN32
#include <Windows.h>
#endif

namespace
{
    bool EqualsChunkId(const std::span<const std::uint8_t> id, const std::array<std::uint8_t, 4>& expected)
    {
        return id.size() == expected.size() && std::equal(id.begin(), id.end(), expected.begin());
    }

    bool IsKnownMetaType(const std::uint8_t type)
    {
        switch (type)
        {
        case 0x00:
        case 0x01:
        case 0x02:
        case 0x03:
        case 0x04:
        case 0x05:
        case 0x06:
        case 0x07:
        case 0x20:
        case 0x21:
        case 0x2F:
        case 0x51:
        case 0x54:
        case 0x58:
        case 0x59:
        case 0x7F:
            return true;
        default:
            return false;
        }
    }

    bool IsValidUtf8(const std::span<const std::uint8_t> text)
    {
        std::size_t index = 0;
        while (index < text.size())
        {
            const std::uint8_t first = text[index];
            if (first < 0x80)
            {
                ++index;
                continue;
            }

            std::size_t continuation_count = 0;
            std::uint32_t code_point = 0;
            if (first >= 0xC2 && first <= 0xDF)
            {
                continuation_count = 1;
                code_point = first & 0x1F;
            }
            else if (first >= 0xE0 && first <= 0xEF)
            {
                continuation_count = 2;
                code_point = first & 0x0F;
            }
            else if (first >= 0xF0 && first <= 0xF4)
            {
                continuation_count = 3;
                code_point = first & 0x07;
            }
            else
            {
                return false;
            }
            if (continuation_count > text.size() - index - 1)
            {
                return false;
            }

            for (std::size_t continuation_index = 1; continuation_index <= continuation_count; ++continuation_index)
            {
                const std::uint8_t byte = text[index + continuation_index];
                if ((byte & 0xC0) != 0x80)
                {
                    return false;
                }
                code_point = (code_point << 6) | (byte & 0x3F);
            }

            const bool overlong = (continuation_count == 1 && code_point < 0x80) ||
                                  (continuation_count == 2 && code_point < 0x800) ||
                                  (continuation_count == 3 && code_point < 0x10000);
            if (overlong || (code_point >= 0xD800 && code_point <= 0xDFFF) || code_point > 0x10FFFF)
            {
                return false;
            }
            index += continuation_count + 1;
        }
        return true;
    }

    std::string DecodeMidiText(const std::vector<std::uint8_t>& text)
    {
        if (text.empty() || IsValidUtf8(text))
        {
            return {text.begin(), text.end()};
        }

#ifdef _WIN32
        if (text.size() <= static_cast<std::size_t>(std::numeric_limits<int>::max()))
        {
            const int source_size = static_cast<int>(text.size());
            const int wide_size =
                MultiByteToWideChar(936, 0, reinterpret_cast<const char*>(text.data()), source_size, nullptr, 0);
            if (wide_size > 0)
            {
                std::wstring wide_text(static_cast<std::size_t>(wide_size), L'\0');
                if (MultiByteToWideChar(936, 0, reinterpret_cast<const char*>(text.data()), source_size,
                                        wide_text.data(), wide_size) == wide_size)
                {
                    const int utf8_size =
                        WideCharToMultiByte(CP_UTF8, 0, wide_text.data(), wide_size, nullptr, 0, nullptr, nullptr);
                    if (utf8_size > 0)
                    {
                        std::string utf8_text(static_cast<std::size_t>(utf8_size), '\0');
                        if (WideCharToMultiByte(CP_UTF8, 0, wide_text.data(), wide_size, utf8_text.data(), utf8_size,
                                                nullptr, nullptr) == utf8_size)
                        {
                            return utf8_text;
                        }
                    }
                }
            }
        }
#endif

        return {text.begin(), text.end()};
    }
}

namespace Interpreter
{
    int MidiFileReader::Load(const std::filesystem::path& path, MidiFile& midi_file, const MidiReadOptions& options)
    {
        LastError = {};
        CurrentPath = path;
        Options = options;
        ExpectedTrackCount = 0;
        Recovered = false;

        if (path.empty() || options.MaxFileSizeBytes == 0)
        {
            SetError(MidiErrorCode::InvalidArgument, 0, std::nullopt, "MIDI路径或读取限制无效。");
            return -1;
        }

        std::error_code file_error;
        const std::uintmax_t file_size = std::filesystem::file_size(path, file_error);
        if (file_error)
        {
            SetError(MidiErrorCode::FileOpenFailed, 0, std::nullopt, "无法取得MIDI文件大小。");
            return -1;
        }
        if (file_size > options.MaxFileSizeBytes || file_size > std::numeric_limits<std::size_t>::max())
        {
            SetError(MidiErrorCode::FileTooLarge, 0, std::nullopt, "MIDI文件超过允许的大小。");
            return -1;
        }

        std::ifstream file(path, std::ios::binary);
        if (!file.is_open())
        {
            SetError(MidiErrorCode::FileOpenFailed, 0, std::nullopt, "无法打开MIDI文件。");
            return -1;
        }

        std::vector<std::uint8_t> data(static_cast<std::size_t>(file_size));
        if (!data.empty())
        {
            file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
        }
        if (!file || static_cast<std::size_t>(file.gcount()) != data.size())
        {
            SetError(MidiErrorCode::FileReadFailed, static_cast<std::size_t>(file.gcount()), std::nullopt,
                     "读取MIDI文件失败。");
            return -1;
        }

        MidiFile parsed_file;
        parsed_file.Path = path;
        if (ParseFile(data, parsed_file) != 0)
        {
            return -1;
        }

        midi_file = std::move(parsed_file);
        return 0;
    }

    const MidiError& MidiFileReader::GetLastError() const
    {
        return LastError;
    }

    int MidiFileReader::ParseFile(const std::span<const std::uint8_t> file_data, MidiFile& midi_file)
    {
        MidiByteReader reader(file_data);
        if (ParseHeader(reader, midi_file) != 0)
        {
            return -1;
        }

        midi_file.Tracks.clear();
        midi_file.Tracks.reserve(ExpectedTrackCount);
        for (std::size_t track_index = 0; track_index < ExpectedTrackCount; ++track_index)
        {
            MidiTrack track;
            if (ParseTrack(reader, track_index, track) != 0)
            {
                return -1;
            }
            midi_file.Tracks.push_back(std::move(track));
        }

        if (Options.Strict && !reader.IsEnd())
        {
            SetError(MidiErrorCode::InvalidTrackLength, reader.GetAbsolutePosition(), std::nullopt,
                     "声明的轨道读取完毕后仍存在额外数据。");
            return -1;
        }

        return 0;
    }

    int MidiFileReader::ParseHeader(MidiByteReader& reader, MidiFile& midi_file)
    {
        const std::size_t chunk_offset = reader.GetAbsolutePosition();
        std::span<const std::uint8_t> chunk_id;
        std::uint32_t chunk_length = 0;
        if (reader.ReadView(4, chunk_id) != 0 || reader.ReadBigEndianUInt32(chunk_length) != 0)
        {
            SetError(MidiErrorCode::UnexpectedEndOfFile, chunk_offset, std::nullopt, "MIDI文件头不完整。");
            return -1;
        }
        if (!EqualsChunkId(chunk_id, MIDI_HEADER_ID))
        {
            SetError(MidiErrorCode::InvalidHeaderChunk, chunk_offset, std::nullopt, "文件不是Standard MIDI File。");
            return -1;
        }
        if (chunk_length < 6 || (Options.Strict && chunk_length != 6))
        {
            SetError(MidiErrorCode::InvalidHeaderLength, chunk_offset + 4, std::nullopt, "MThd区块长度必须为6。");
            return -1;
        }

        const std::size_t header_data_offset = reader.GetAbsolutePosition();
        std::span<const std::uint8_t> header_data;
        if (reader.ReadView(chunk_length, header_data) != 0)
        {
            SetError(MidiErrorCode::UnexpectedEndOfFile, header_data_offset, std::nullopt, "MThd区块数据不完整。");
            return -1;
        }

        MidiByteReader header_reader(header_data, header_data_offset);
        std::uint16_t format = 0;
        std::uint16_t track_count = 0;
        std::uint16_t division = 0;
        if (header_reader.ReadBigEndianUInt16(format) != 0 || header_reader.ReadBigEndianUInt16(track_count) != 0 ||
            header_reader.ReadBigEndianUInt16(division) != 0)
        {
            SetError(MidiErrorCode::InvalidHeaderLength, header_data_offset, std::nullopt, "MThd区块缺少固定字段。");
            return -1;
        }
        if (format > static_cast<std::uint16_t>(MidiFormat::IndependentTracks) || track_count == 0 ||
            (format == 0 && track_count != 1))
        {
            SetError(MidiErrorCode::UnsupportedFormat, header_data_offset, std::nullopt,
                     "MIDI格式编号或轨道数量无效。");
            return -1;
        }

        midi_file.Format = static_cast<MidiFormat>(format);
        ExpectedTrackCount = track_count;
        if ((division & 0x8000) == 0)
        {
            const std::uint16_t ticks_per_quarter = division & 0x7FFF;
            if (ticks_per_quarter == 0)
            {
                SetError(MidiErrorCode::InvalidTimeDivision, header_data_offset + 4, std::nullopt, "PPQN不能为0。");
                return -1;
            }

            midi_file.TimeDivision.Mode = MidiTimeDivisionMode::PPQN;
            midi_file.TimeDivision.TicksPerQuarterNote = ticks_per_quarter;
            midi_file.TimeDivision.FramesPerSecond = 0;
            midi_file.TimeDivision.TicksPerFrame = 0;
            return 0;
        }

        const std::int8_t smpte_code = static_cast<std::int8_t>((division >> 8) & 0xFF);
        const int frames_per_second = -static_cast<int>(smpte_code);
        const std::uint8_t ticks_per_frame = static_cast<std::uint8_t>(division & 0xFF);
        if ((frames_per_second != 24 && frames_per_second != 25 && frames_per_second != 29 &&
             frames_per_second != 30) ||
            ticks_per_frame == 0)
        {
            SetError(MidiErrorCode::InvalidTimeDivision, header_data_offset + 4, std::nullopt, "SMPTE时间基准无效。");
            return -1;
        }

        midi_file.TimeDivision.Mode = MidiTimeDivisionMode::SMPTE;
        midi_file.TimeDivision.TicksPerQuarterNote = 0;
        midi_file.TimeDivision.FramesPerSecond = static_cast<std::uint8_t>(frames_per_second);
        midi_file.TimeDivision.TicksPerFrame = ticks_per_frame;
        return 0;
    }

    int MidiFileReader::ParseTrack(MidiByteReader& reader, const std::size_t track_index, MidiTrack& track)
    {
        const std::size_t chunk_offset = reader.GetAbsolutePosition();
        std::span<const std::uint8_t> chunk_id;
        std::uint32_t chunk_length = 0;
        if (reader.ReadView(4, chunk_id) != 0 || reader.ReadBigEndianUInt32(chunk_length) != 0)
        {
            SetError(MidiErrorCode::UnexpectedEndOfFile, chunk_offset, track_index, "MTrk区块头不完整。");
            return -1;
        }
        if (!EqualsChunkId(chunk_id, MIDI_TRACK_ID))
        {
            SetError(MidiErrorCode::InvalidTrackChunk, chunk_offset, track_index, "缺少MTrk轨道区块。");
            return -1;
        }

        const std::size_t track_data_offset = reader.GetAbsolutePosition();
        std::size_t track_data_size = chunk_length;
        // 仅在最后一轨有额外字节时放宽边界。仍逐事件解析，并要求合法的结束事件。
        const bool hasTail = track_index + 1 == ExpectedTrackCount && reader.GetRemainingSize() > track_data_size;
        const bool recover = Options.RecoverLastTrack && hasTail;
        if (hasTail && (recover || !Options.Strict))
        {
            track_data_size = reader.GetRemainingSize();
        }
        std::span<const std::uint8_t> track_data;
        if (reader.ReadView(track_data_size, track_data) != 0)
        {
            SetError(MidiErrorCode::InvalidTrackLength, track_data_offset, track_index,
                     "MTrk声明长度超过文件剩余数据。");
            return -1;
        }
        if (recover && track_data.size() - chunk_length >= 4)
        {
            const auto extra = track_data.subspan(chunk_length, 4);
            if (EqualsChunkId(extra, MIDI_TRACK_ID) || EqualsChunkId(extra, MIDI_HEADER_ID))
            {
                SetError(MidiErrorCode::InvalidTrackLength, track_data_offset + chunk_length, track_index,
                         "声明的音轨数与文件中的 MIDI 区块不一致。");
                return -1;
            }
        }

        MidiByteReader track_reader(track_data, track_data_offset);
        std::uint64_t absolute_tick = 0;
        std::uint8_t running_status = 0;
        std::size_t sequence_index = 0;
        while (!track_reader.IsEnd())
        {
            MidiEvent event;
            if (ParseEvent(track_reader, track_index, sequence_index, absolute_tick, running_status, event) != 0)
            {
                return -1;
            }

            if (const auto* meta = std::get_if<MidiMetaEvent>(&event.Data))
            {
                if (meta->Type == 0x03 && track.Name.empty())
                {
                    track.Name = DecodeMidiText(meta->Data);
                }
                if (meta->Type == 0x2F)
                {
                    if (Options.Strict && !meta->Data.empty())
                    {
                        SetError(MidiErrorCode::InvalidEventData, track_reader.GetAbsolutePosition(), track_index,
                                 "End Of Track事件长度必须为0。");
                        return -1;
                    }
                    track.HasEndOfTrack = true;
                    if (Options.Strict && !track_reader.IsEnd() &&
                        !(recover && track_reader.GetPosition() == chunk_length))
                    {
                        SetError(MidiErrorCode::InvalidTrackLength, track_reader.GetAbsolutePosition(), track_index,
                                 "End Of Track之后仍存在轨道数据。");
                        return -1;
                    }
                }
            }

            track.Events.push_back(std::move(event));
            ++sequence_index;
            // 宽松模式允许某些导出器在End Of Track之后留下重复事件或填充字节。
            if (track.HasEndOfTrack && (recover || !Options.Strict))
            {
                break;
            }
        }

        if (Options.Strict && !track.HasEndOfTrack)
        {
            SetError(MidiErrorCode::MissingEndOfTrack, track_data_offset + track_data_size, track_index,
                     "轨道缺少End Of Track事件。");
            return -1;
        }
        Recovered = recover;
        return 0;
    }

    int MidiFileReader::ParseEvent(MidiByteReader& reader, const std::size_t track_index,
                                   const std::size_t sequence_index, std::uint64_t& absolute_tick,
                                   std::uint8_t& running_status, MidiEvent& event)
    {
        const std::size_t event_offset = reader.GetAbsolutePosition();
        std::uint32_t delta_tick = 0;
        if (reader.ReadVariableLengthQuantity(delta_tick) != 0)
        {
            SetError(MidiErrorCode::InvalidVariableLengthQuantity, event_offset, track_index,
                     "事件Delta Tick不是有效的VLQ。");
            return -1;
        }
        if (delta_tick > std::numeric_limits<std::uint64_t>::max() - absolute_tick)
        {
            SetError(MidiErrorCode::IntegerOverflow, event_offset, track_index, "事件绝对Tick溢出。");
            return -1;
        }
        absolute_tick += delta_tick;

        std::uint8_t first_byte = 0;
        if (reader.ReadUInt8(first_byte) != 0)
        {
            SetError(MidiErrorCode::UnexpectedEndOfFile, reader.GetAbsolutePosition(), track_index,
                     "事件缺少状态字节。");
            return -1;
        }

        std::uint8_t status = first_byte;
        bool has_first_data = false;
        std::uint8_t first_data = 0;
        if (first_byte < 0x80)
        {
            if (running_status < 0x80 || running_status >= 0xF0)
            {
                SetError(MidiErrorCode::InvalidRunningStatus, event_offset, track_index,
                         "数据字节之前没有可复用的通道状态。");
                return -1;
            }
            status = running_status;
            has_first_data = true;
            first_data = first_byte;
        }
        else if (status < 0xF0)
        {
            running_status = status;
        }
        else
        {
            running_status = 0;
        }

        event.DeltaTick = delta_tick;
        event.AbsoluteTick = absolute_tick;
        event.SequenceIndex = sequence_index;

        if (status < 0xF0)
        {
            const std::uint8_t message_type = status & 0xF0;
            const std::uint8_t data_size = message_type == 0xC0 || message_type == 0xD0 ? 1 : 2;
            MidiChannelEvent channel_event;
            channel_event.MessageType = static_cast<MidiChannelMessageType>(message_type);
            channel_event.Channel = status & 0x0F;
            channel_event.DataSize = data_size;

            std::size_t data_index = 0;
            if (has_first_data)
            {
                channel_event.Data[data_index++] = first_data;
            }
            while (data_index < data_size)
            {
                if (reader.ReadUInt8(channel_event.Data[data_index]) != 0)
                {
                    SetError(MidiErrorCode::UnexpectedEndOfFile, reader.GetAbsolutePosition(), track_index,
                             "通道事件数据不完整。");
                    return -1;
                }
                ++data_index;
            }
            for (std::size_t index = 0; index < data_size; ++index)
            {
                if (channel_event.Data[index] >= 0x80)
                {
                    SetError(MidiErrorCode::InvalidEventData, event_offset, track_index,
                             "MIDI通道事件数据字节超出0至127。");
                    return -1;
                }
            }

            event.Data = channel_event;
            return 0;
        }

        if (status == 0xFF)
        {
            MidiMetaEvent meta_event;
            std::uint32_t data_size = 0;
            if (reader.ReadUInt8(meta_event.Type) != 0 || reader.ReadVariableLengthQuantity(data_size) != 0)
            {
                SetError(MidiErrorCode::UnexpectedEndOfFile, reader.GetAbsolutePosition(), track_index,
                         "Meta事件头不完整。");
                return -1;
            }
            if (reader.ReadBytes(data_size, meta_event.Data) != 0)
            {
                SetError(MidiErrorCode::UnexpectedEndOfFile, reader.GetAbsolutePosition(), track_index,
                         "Meta事件载荷不完整。");
                return -1;
            }
            if (!Options.PreserveUnknownEvents && !IsKnownMetaType(meta_event.Type))
            {
                meta_event.Data.clear();
            }
            event.Data = std::move(meta_event);
            return 0;
        }

        if (status == 0xF0 || status == 0xF7)
        {
            MidiSysExEvent system_event;
            system_event.Type = status == 0xF0 ? MidiSysExType::Start : MidiSysExType::Escape;
            std::uint32_t data_size = 0;
            if (reader.ReadVariableLengthQuantity(data_size) != 0 ||
                reader.ReadBytes(data_size, system_event.Data) != 0)
            {
                SetError(MidiErrorCode::UnexpectedEndOfFile, reader.GetAbsolutePosition(), track_index,
                         "SysEx事件载荷不完整。");
                return -1;
            }
            if (!Options.PreserveUnknownEvents)
            {
                system_event.Data.clear();
            }
            event.Data = std::move(system_event);
            return 0;
        }

        SetError(MidiErrorCode::InvalidEventStatus, event_offset, track_index, "SMF轨道包含不支持的系统状态字节。");
        return -1;
    }

    void MidiFileReader::SetError(const MidiErrorCode code, const std::size_t byte_offset,
                                  const std::optional<std::size_t> track_index, const std::string& message)
    {
        LastError.Code = code;
        LastError.Path = CurrentPath;
        LastError.ByteOffset = byte_offset;
        LastError.TrackIndex = track_index;
        LastError.Message = message;
    }
}
