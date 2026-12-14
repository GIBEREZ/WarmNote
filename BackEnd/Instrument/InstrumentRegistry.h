#pragma once

#include "InstrumentProfile.h"

#include <span>

namespace Instrument
{
    // 内置配置只初始化一次，返回的引用在进程运行期间有效。
    [[nodiscard]] std::span<const InstrumentProfile> All();
    [[nodiscard]] const InstrumentProfile* Find(int id);
}
