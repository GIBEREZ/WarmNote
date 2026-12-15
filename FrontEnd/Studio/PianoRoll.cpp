#include "PianoRoll.h"
#include <RmlUi/Core/MeshUtilities.h>
#include <RmlUi/Core/RenderManager.h>
#include <algorithm>
#include <cmath>

namespace FrontEnd
{
    void PianoRoll::OnRender()
    {
        const auto size = GetBox().GetSize(Rml::BoxArea::Content);
        if (size.x < 1 || size.y < 1) return;
        if (Dirty || size != lastSize)
        {
            Build(size);
            lastSize = size;
            Dirty = false;
        }
        geometry.Render(GetAbsoluteOffset().Round());
    }

    void PianoRoll::Build(Rml::Vector2f size)
    {
        Rml::Mesh mesh;
        const auto rect = [&](float x, float y, float w, float h, int rgb)
        {
            Rml::MeshUtilities::GenerateQuad(
                mesh, {x, y}, {w, h},
                Rml::ColourbPremultiplied(Rml::byte(rgb >> 16), Rml::byte(rgb >> 8), Rml::byte(rgb), 255));
        };
        const float dp = GetContext()->GetDensityIndependentPixelRatio();
        const float keyboard = std::round(22 * dp);
        const float width = std::max(1.f, size.x - keyboard);
        const float row = size.y / (High - Low + 1);
        rect(0, 0, size.x, size.y, 0xfaf9ff);
        rect(0, 0, keyboard, size.y, 0xffffff);
        for (int pitch = Low; pitch <= High; ++pitch)
        {
            const float y = std::round((High - pitch) * row);
            const float height = std::round((High - pitch + 1) * row) - y;
            const int step = pitch % 12;
            if (step == 1 || step == 3 || step == 6 || step == 8 || step == 10)
            {
                rect(0, y, keyboard * .62f, height, 0x8984aa);
                rect(keyboard, y, width, height, 0xf1effb);
            }
            if (step == 0) rect(0, y + height - 1, size.x, 1, 0xdcd8f1);
        }
        for (int i = 0; i < 16; ++i)
            rect(keyboard + std::round(width * i / 16), 0, 1, size.y, i % 4 ? 0xeceaf7 : 0xd9d5ee);

        for (const auto& note : Notes)
        {
            if (note.Start >= Begin + Span || note.End < Begin || (note.End == Begin && note.Start < Begin)) continue;
            const float x = std::clamp(float((note.Start - Begin) / Span) * width, 0.f, width - 1);
            const float end = std::min(width, std::max(x + 2 * dp, float((note.End - Begin) / Span) * width));
            const float h = std::max(1.f, row * .85f);
            const float y = (High - note.Pitch + .5f) * row - h * .5f;
            rect(keyboard + x, y, end - x, h, Colors[note.Part % Colors.size()]);
        }
        geometry = GetRenderManager()->MakeGeometry(std::move(mesh));
    }
}
