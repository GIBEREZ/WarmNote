#pragma once
#include <RmlUi/Core.h>
#include <array>
#include <cmath>
#include <format>

namespace FrontEnd
{
    inline constexpr std::array Semitones{"智能", "向下", "向上", "舍弃", "严格"};

    inline std::string Stamp(double seconds, bool fine = false)
    {
        const auto ms = std::llround(seconds * 1000);
        auto stamp = std::format("{:02}:{:02}", ms / 60000, ms / 1000 % 60);
        if (fine) stamp += std::format(".{:03}", ms % 1000);
        return stamp;
    }

    inline void Enable(Rml::Element& element, bool enabled)
    {
        element.SetClass("unavailable", !enabled);
        if (enabled)
            element.RemoveAttribute("disabled");
        else
            element.SetAttribute("disabled", "disabled");
    }

}
