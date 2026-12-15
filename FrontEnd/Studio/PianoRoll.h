#pragma once
#include "Studio.h"
#include <RmlUi/Core.h>
#include <array>

namespace FrontEnd
{
    inline constexpr std::array Colors{0x7664cf, 0xd86697, 0x309aa6, 0x5786d3, 0xc7833c, 0x995ab2};
    // 所有音符共用一个网格，避免为大型 MIDI 的每个音符创建一个界面元素。
    class PianoRoll final : public Rml::Element
    {
      public:
        using Rml::Element::Element;

        std::vector<BackEnd::PreviewNote> Notes;
        double Begin = 0, Span = 1;
        int Low = 48, High = 84;
        bool Dirty = true;

      private:
        Rml::Geometry geometry;
        Rml::Vector2f lastSize{};

        void OnRender() override;
        void Build(Rml::Vector2f size);
    };
}
