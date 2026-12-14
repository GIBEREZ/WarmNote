#include "SpecialKeyLayer.h"

#include <Windows.h>

// 同一拍可同时击打多个鼓位，每个键都必须在本乐器的配置内。
bool SpecialKeyLayer::Prepare(const Control::ActionContext& context, std::string_view payload,
                              Control::KeyStroke& stroke) const
{
    if (context.Type == "Drum")
    {
        if (!Control::ParseKeyCodePayload(payload, stroke.Keys)) return false;
        for (int code : stroke.Keys)
        {
            const char key = static_cast<char>(code);
            if (!context.Profile.AllowsKey(context.Layout, context.Type, {&key, 1})) return false;
        }
        return true;
    }
    if (!context.Profile.AllowsKey(context.Layout, context.Type, payload))
        return false;
    if (payload == "Tab")
        stroke.Keys = {VK_TAB};
    else if (payload == "F10")
        stroke.Keys = {VK_F10};
    else if (payload == "Up")
        stroke.Keys = {VK_UP};
    else if (payload == "Down")
        stroke.Keys = {VK_DOWN};
    else
        return payload.size() == 1 && Control::ParseKeyCodePayload(payload, stroke.Keys);
    return true;
}
