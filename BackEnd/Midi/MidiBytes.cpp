#include "MidiBytes.h"

#include <array>

namespace Interpreter
{
    MidiByteReader::MidiByteReader(const std::span<const std::uint8_t> data, const std::size_t base_offset)
        : Data(data), BaseOffset(base_offset)
    {
    }

    std::size_t MidiByteReader::GetPosition() const
    {
        return Position;
    }

    std::size_t MidiByteReader::GetAbsolutePosition() const
    {
        return BaseOffset + Position;
    }

    std::size_t MidiByteReader::GetRemainingSize() const
    {
        return Data.size() - Position;
    }

    bool MidiByteReader::IsEnd() const
    {
        return Position == Data.size();
    }

    int MidiByteReader::ReadUInt8(std::uint8_t& value)
    {
        if (Position >= Data.size())
        {
            return -1;
        }

        value = Data[Position++];
        return 0;
    }

    int MidiByteReader::ReadBigEndianUInt16(std::uint16_t& value)
    {
        if (GetRemainingSize() < 2)
        {
            return -1;
        }

        value = static_cast<std::uint16_t>((static_cast<std::uint16_t>(Data[Position]) << 8) | Data[Position + 1]);
        Position += 2;
        return 0;
    }

    int MidiByteReader::ReadBigEndianUInt32(std::uint32_t& value)
    {
        if (GetRemainingSize() < 4)
        {
            return -1;
        }

        value = (static_cast<std::uint32_t>(Data[Position]) << 24) |
                (static_cast<std::uint32_t>(Data[Position + 1]) << 16) |
                (static_cast<std::uint32_t>(Data[Position + 2]) << 8) | static_cast<std::uint32_t>(Data[Position + 3]);
        Position += 4;
        return 0;
    }

    int MidiByteReader::ReadVariableLengthQuantity(std::uint32_t& value)
    {
        value = 0;
        for (int index = 0; index < 4; ++index)
        {
            std::uint8_t byte = 0;
            if (ReadUInt8(byte) != 0)
            {
                return -1;
            }

            value = (value << 7) | (byte & 0x7F);
            if ((byte & 0x80) == 0)
            {
                return 0;
            }
        }

        return -1;
    }

    int MidiByteReader::ReadBytes(const std::size_t size, std::vector<std::uint8_t>& bytes)
    {
        if (size > GetRemainingSize())
        {
            return -1;
        }

        bytes.assign(Data.begin() + static_cast<std::ptrdiff_t>(Position),
                     Data.begin() + static_cast<std::ptrdiff_t>(Position + size));
        Position += size;
        return 0;
    }

    int MidiByteReader::ReadView(const std::size_t size, std::span<const std::uint8_t>& view)
    {
        if (size > GetRemainingSize())
        {
            return -1;
        }

        view = Data.subspan(Position, size);
        Position += size;
        return 0;
    }

    int MidiByteReader::Skip(const std::size_t size)
    {
        if (size > GetRemainingSize())
        {
            return -1;
        }

        Position += size;
        return 0;
    }

    void MidiByteWriter::WriteUInt8(const std::uint8_t value)
    {
        Data.push_back(value);
    }

    void MidiByteWriter::WriteBigEndianUInt16(const std::uint16_t value)
    {
        Data.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
        Data.push_back(static_cast<std::uint8_t>(value & 0xFF));
    }

    void MidiByteWriter::WriteBigEndianUInt32(const std::uint32_t value)
    {
        Data.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFF));
        Data.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
        Data.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
        Data.push_back(static_cast<std::uint8_t>(value & 0xFF));
    }

    int MidiByteWriter::WriteVariableLengthQuantity(const std::uint32_t value)
    {
        if (value > MAX_VLQ_VALUE)
        {
            return -1;
        }

        std::array<std::uint8_t, 4> bytes{};
        std::size_t count = 1;
        std::uint32_t remaining = value;
        bytes[3] = static_cast<std::uint8_t>(remaining & 0x7F);
        while ((remaining >>= 7) != 0)
        {
            bytes[3 - count] = static_cast<std::uint8_t>((remaining & 0x7F) | 0x80);
            ++count;
        }

        Data.insert(Data.end(), bytes.end() - static_cast<std::ptrdiff_t>(count), bytes.end());
        return 0;
    }

    void MidiByteWriter::WriteBytes(const std::span<const std::uint8_t> bytes)
    {
        Data.insert(Data.end(), bytes.begin(), bytes.end());
    }

    const std::vector<std::uint8_t>& MidiByteWriter::GetData() const
    {
        return Data;
    }

    void MidiByteWriter::Clear()
    {
        Data.clear();
    }
}
