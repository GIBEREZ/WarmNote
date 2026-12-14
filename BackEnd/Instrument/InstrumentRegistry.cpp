#include "InstrumentRegistry.h"

namespace Instrument
{
    std::span<const InstrumentProfile> All()
    {
        static const InstrumentProfile profiles[] = {
#include "instrument_data.inc"
        };
        return profiles;
    }

    const InstrumentProfile* Find(int id)
    {
        for (const auto& profile : All())
            if (profile.Id == id)
                return &profile;
        return nullptr;
    }

    const char* Name(int id)
    {
        const auto* profile = Find(id);
        return profile ? profile->Name.data() : "未知乐器";
    }
}
