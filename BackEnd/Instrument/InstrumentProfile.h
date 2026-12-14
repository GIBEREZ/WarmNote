#pragma once

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

inline constexpr int MI_HARP = 10001;
inline constexpr int MI_ELECTRIC_GUITAR = 10002;
inline constexpr int MI_PIPA = 10003;
inline constexpr int MI_VIOLIN = 10004;
inline constexpr int MI_FLUTE = 10005;
inline constexpr int MI_LYRE = 10006;
inline constexpr int MI_SUONA = 10007;
inline constexpr int MI_XUN = 10008;
inline constexpr int MI_HARMONICA = 10009;
inline constexpr int MI_WINDFEATHER_DRUM = 10010;
inline constexpr int MI_TAMBOURINE = 10011;

namespace Instrument
{
    // KeySlot 的存储顺序和标准 21 键布局。写谱时按乐器的实际布局校验。
    inline constexpr std::string_view SCORE_KEYS = "ZXCVBNMASDFGHJQWERTYU";
    inline constexpr std::string_view SCORE_LAYOUT = "QWERTYU ASDFGHJ ZXCVBNM";
    using KeySlot = std::array<bool, SCORE_KEYS.size()>;

    enum class Family { Plucked, Bowed, ElectricGuitar, Wind, Percussion };

    struct Range
    {
        int Min;
        int Max;
        bool operator==(const Range&) const = default;
    };

    struct InstrumentLayout
    {
        std::string_view Keys; // 从上到下，每排七键，排间一个空格
        std::vector<int> RowC; // 各排 Do 的 MIDI 音高，从高到低
        static constexpr std::array Scale{0, 2, 4, 5, 7, 9, 11};
        static constexpr std::size_t RowStride = Scale.size() + 1;

        [[nodiscard]] std::optional<Range> NominalRange() const
        {
            if (RowC.empty())
                return std::nullopt;
            return Range{RowC.back(), RowC.front() + Scale.back()};
        }

        [[nodiscard]] std::optional<int> PitchForKey(char key) const
        {
            const auto pos = Keys.find(key);
            if (pos == Keys.npos || key == ' ')
                return std::nullopt;
            return RowC[pos / RowStride] + Scale[pos % RowStride];
        }
    };

    struct ActionKey
    {
        std::string_view Action;
        std::string_view Key;
    };

    struct InstrumentProfile
    {
        int Id;
        std::string_view Name;
        Family Type;
        bool Sustain; // 持键可持续发出旋律音
        std::optional<int> SuggestedPolyphony; // 编曲建议，打击乐留空
        std::vector<InstrumentLayout> Layouts;
        std::vector<ActionKey> Actions; // 允许在谱面中使用的特殊键
        int ReleaseGapMs = 0; // 同键复奏或单音换气的建议间隙，并非游戏硬限制
        std::vector<int> RhythmBpms{}; // 游戏节奏模式的预设，工坊仅用于设定导出速度
        int MinHoldMs = 0; // 单音自动长按的起音目标，遇到后续起音仍须提前松键

        [[nodiscard]] std::string DrumKeys() const
        {
            std::string keys;
            for (const auto& binding : Actions)
                if (binding.Action == "Drum") keys += binding.Key;
            return keys;
        }

        [[nodiscard]] const InstrumentLayout* DefaultLayout() const
        {
            return Layouts.empty() ? nullptr : &Layouts.front();
        }

        [[nodiscard]] const InstrumentLayout* FindLayout(std::size_t key_count) const
        {
            for (const auto& layout : Layouts)
                if (layout.RowC.size() * InstrumentLayout::Scale.size() == key_count)
                    return &layout;
            return nullptr;
        }

        [[nodiscard]] bool HasLayout(std::string_view keys) const
        {
            if (Layouts.empty())
                return keys == "-";
            return std::ranges::find(Layouts, keys, &InstrumentLayout::Keys) != Layouts.end();
        }

        [[nodiscard]] bool HasAction(std::string_view action) const
        {
            if (action == "KeyCodeInput")
                return !Layouts.empty();
            if (action == "Hold")
                return Sustain && !Layouts.empty();
            return std::ranges::find(Actions, action, &ActionKey::Action) != Actions.end();
        }

        [[nodiscard]] bool AllowsKey(std::string_view layout, std::string_view action, std::string_view key) const
        {
            if (!HasLayout(layout) || !HasAction(action))
                return false;
            if (action == "KeyCodeInput" || action == "Hold" || action == "Tremolo")
                return key.size() == 1 && key[0] >= 'A' && key[0] <= 'Z' && layout.find(key[0]) != layout.npos;
            return std::ranges::any_of(Actions, [&](const ActionKey& binding) {
                return binding.Action == action && binding.Key == key;
            });
        }
    };

    [[nodiscard]] const char* Name(int id);
}
