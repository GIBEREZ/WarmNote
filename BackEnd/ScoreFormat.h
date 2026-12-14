#pragma once

#include "Instrument/InstrumentProfile.h"

#include <cstdint>

// .param 读写共用的魔数和版本号。
inline constexpr std::uint32_t SCORE_MAGIC = 1464750897;
inline constexpr int SCORE_VERSION = 1;
