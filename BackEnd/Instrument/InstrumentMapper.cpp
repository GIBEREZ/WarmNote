#include "InstrumentMapper.h"

namespace Instrument
{
    InstrumentMapper::InstrumentMapper(const InstrumentLayout& layout)
    {
        for (char key : layout.Keys)
        {
            const auto pitch = layout.PitchForKey(key);
            if (pitch && *pitch >= 0 && *pitch < int(Keys.size()))
            {
                Keys[*pitch] = key;
                Classes[*pitch % 12] = true;
            }
        }
    }

    char InstrumentMapper::Key(int pitch) const
    {
        return pitch >= 0 && pitch < int(Keys.size()) ? Keys[pitch] : 0;
    }

    bool InstrumentMapper::HasPitchClass(int pitch) const
    {
        return Classes[(pitch % 12 + 12) % 12];
    }
}
