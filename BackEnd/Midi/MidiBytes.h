#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace Interpreter
{
    inline constexpr std::uint32_t MAX_VLQ_VALUE = 0x0FFFFFFF;

    // 只负责有边界检查的二进制读取，不理解Chunk和MIDI事件语义。
    class MidiByteReader
    {
      public:
        explicit MidiByteReader(std::span<const std::uint8_t> data, std::size_t base_offset = 0);

        [[nodiscard]] std::size_t GetPosition() const;
        [[nodiscard]] std::size_t GetAbsolutePosition() const;
        [[nodiscard]] std::size_t GetRemainingSize() const;
        [[nodiscard]] bool IsEnd() const;
        [[nodiscard]] int ReadUInt8(std::uint8_t& value);
        [[nodiscard]] int ReadBigEndianUInt16(std::uint16_t& value);
        [[nodiscard]] int ReadBigEndianUInt32(std::uint32_t& value);
        [[nodiscard]] int ReadVariableLengthQuantity(std::uint32_t& value);
        [[nodiscard]] int ReadBytes(std::size_t size, std::vector<std::uint8_t>& bytes);
        [[nodiscard]] int ReadView(std::size_t size, std::span<const std::uint8_t>& view);
        [[nodiscard]] int Skip(std::size_t size);

      private:
        std::span<const std::uint8_t> Data;
        std::size_t BaseOffset = 0;
        std::size_t Position = 0;
    };

    // 与MidiByteReader对应，负责大端序、VLQ和原始字节写入。
    class MidiByteWriter
    {
      public:
        void WriteUInt8(std::uint8_t value);
        void WriteBigEndianUInt16(std::uint16_t value);
        void WriteBigEndianUInt32(std::uint32_t value);
        [[nodiscard]] int WriteVariableLengthQuantity(std::uint32_t value);
        void WriteBytes(std::span<const std::uint8_t> bytes);
        [[nodiscard]] const std::vector<std::uint8_t>& GetData() const;
        void Clear();

      private:
        std::vector<std::uint8_t> Data;
    };
}
