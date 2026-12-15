#pragma once
#include "InstrumentProfile.h"

namespace Instrument
{
    // 只反查所选布局的实际音高。变调和取舍由编曲器处理。
    class InstrumentMapper
    {
      public:
        explicit InstrumentMapper(const InstrumentLayout& layout);
        [[nodiscard]] char Key(int pitch) const;
        [[nodiscard]] bool HasPitchClass(int pitch) const;

      private:
        std::array<char, 128> Keys{};
        std::array<bool, 12> Classes{};
    };
}
