#include "KeyCodeInputLayer.h"

// KeyCodeInput 和 Hold 共享和弦语法，时长由分发器解析。
bool KeyCodeInputLayer::Prepare(const Control::ActionContext& context, std::string_view payload,
                                Control::KeyStroke& stroke) const
{
    if (!Control::ParseKeyCodePayload(payload, stroke.Keys))
        return false;
    for (int code : stroke.Keys)
    {
        const char key = static_cast<char>(code);
        if (!context.Profile.AllowsKey(context.Layout, context.Type, {&key, 1}))
            return false;
    }
    return true;
}
