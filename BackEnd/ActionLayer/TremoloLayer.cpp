#include "TremoloLayer.h"

#include <Windows.h>

bool TremoloLayer::Prepare(const Control::ActionContext& context, std::string_view payload,
                           Control::KeyStroke& stroke) const
{
    if (payload.size() != 1 || !Control::ParseKeyCodePayload(payload, stroke.Keys))
        return false;
    const char note = static_cast<char>(stroke.Keys.front());
    if (!context.Profile.AllowsKey(context.Layout, context.Type, {&note, 1}))
        return false;
    stroke.Keys.insert(stroke.Keys.begin(), VK_SHIFT);
    return true;
}
