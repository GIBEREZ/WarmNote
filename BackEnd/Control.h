#pragma once

#include "Instrument/InstrumentProfile.h"

#include <chrono>
#include <map>
#include <memory>
#include <span>
#include <stop_token>
#include <string>
#include <vector>

namespace Control
{
    struct ActionContext
    {
        const Instrument::InstrumentProfile& Profile;
        std::string_view Layout;
        std::string_view Type;
    };

    struct KeyStroke
    {
        std::vector<int> Keys; // 按下顺序，松开时逆序
        int DurationMs = 0;
    };

    // 加载时把谱面动作编译为按键，执行时由同一条时间轴管理按下与松开。
    class ActionLayer
    {
      public:
        virtual ~ActionLayer() = default;
        [[nodiscard]] virtual bool Prepare(const ActionContext& context, std::string_view payload,
                                           KeyStroke& stroke) const = 0;
    };

    using ActionLayerCreator = std::unique_ptr<ActionLayer> (*)();

    class ActionDispatcher
    {
      public:
        ActionDispatcher();
        [[nodiscard]] int RegisterLayer(const std::string& type, ActionLayerCreator creator);
        [[nodiscard]] bool Supports(const Instrument::InstrumentProfile& profile, const std::string& type) const;
        [[nodiscard]] bool Prepare(const ActionContext& context, std::string_view payload, int duration_ms,
                                   KeyStroke& stroke) const;

      private:
        std::map<std::string, std::unique_ptr<ActionLayer>, std::less<>> Layers;
    };

    [[nodiscard]] bool ParseKeyCodePayload(std::string_view payload, std::vector<int>& keycodes);
    [[nodiscard]] bool CanOverlap(std::span<const int> first, std::span<const int> second);

    // 返回实际提交的前缀长度。离线测试通过该接口记录事件，无需向桌面发送按键。
    struct KeyOutput
    {
        virtual ~KeyOutput() = default;
        [[nodiscard]] virtual bool Active() const noexcept { return true; }
        virtual std::size_t Send(std::span<const int> keys, bool key_up) noexcept = 0;
    };

    class Keyboard
    {
      public:
        using Time = std::chrono::steady_clock::time_point;
        explicit Keyboard(KeyOutput* output = nullptr);
        ~Keyboard();
        Keyboard(const Keyboard&) = delete;
        Keyboard& operator=(const Keyboard&) = delete;

        [[nodiscard]] bool Press(std::span<const int> keys, Time until, std::stop_token stop = {});
        [[nodiscard]] bool ReleaseDue(Time now);
        [[nodiscard]] bool ReleaseAll();
        [[nodiscard]] Time NextRelease() const;

      private:
        struct HeldKey
        {
            int Code;
            Time Until;
        };
        std::vector<HeldKey> Held;
        KeyOutput& Output;
    };

    int MouseClick(int x, int y);
    int KeyCodeTap(int keycode, int ms, std::stop_token stop = {});
    int KeyCodeTap(const std::vector<int>& keycodes, int ms, std::stop_token stop = {});
    bool WaitUntil(std::chrono::steady_clock::time_point deadline, std::stop_token stop);
    int KeycodeInput(int keycode);
}
