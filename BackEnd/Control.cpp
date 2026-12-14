#include "Control.h"
#include "action_layer_declaration.h"
#include "Log.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

#include <Windows.h>

namespace Control
{
    template <typename Layer>
    std::unique_ptr<ActionLayer> CreateLayer()
    {
        return std::make_unique<Layer>();
    }

    struct BuiltinActionLayerEntry
    {
        const char* ActionType;
        ActionLayerCreator Creator;
    };

    // 表项由warmnote_add_action_layer在CMake配置阶段自动生成。
    constexpr BuiltinActionLayerEntry BuiltinActionLayers[] =
    {
#include "action_layer_registry.h"
    };

    ActionDispatcher::ActionDispatcher()
    {
        for (const auto& entry : BuiltinActionLayers)
            if (RegisterLayer(entry.ActionType, entry.Creator) != 0)
                WARM_LOGE("动作注册失败：%s。", entry.ActionType);
    }

    int ActionDispatcher::RegisterLayer(const std::string& type, ActionLayerCreator creator)
    {
        if (type.empty() || !creator || Layers.contains(type))
            return -1;
        auto layer = creator();
        if (!layer)
            return -1;
        Layers.emplace(type, std::move(layer));
        return 0;
    }

    bool ActionDispatcher::Supports(const Instrument::InstrumentProfile& profile, const std::string& type) const
    {
        return Layers.contains(type) && profile.HasAction(type);
    }

    bool ActionDispatcher::Prepare(const ActionContext& context, std::string_view payload,
                                   int duration_ms, KeyStroke& stroke) const
    {
        stroke = {};
        const auto type = context.Type;
        const auto layer = Layers.find(type);
        if (duration_ms < 0 || layer == Layers.end() || !context.Profile.HasAction(type)
            || !context.Profile.HasLayout(context.Layout))
            return false;

        const auto at = payload.find('@');
        if (at != payload.npos)
        {
            if (type != "Hold" && type != "Tremolo" && type != "PowerChord" &&
                type != "PitchBend" && type != "Shake")
                return false;
            const auto end = payload.data() + payload.size();
            const auto parsed = std::from_chars(payload.data() + at + 1, end, duration_ms);
            if (parsed.ec != std::errc{} || parsed.ptr != end || duration_ms <= 0)
                return false;
            payload = payload.substr(0, at);
        }
        else if (type == "Hold" || type == "Shake")
            return false;

        KeyStroke prepared{{}, duration_ms};
        if (payload.empty() || !layer->second->Prepare(context, payload, prepared) || prepared.Keys.empty())
            return false;
        stroke = std::move(prepared);
        return true;
    }

    bool ParseKeyCodePayload(std::string_view payload, std::vector<int>& keycodes)
    {
        keycodes.clear();
        if (payload.empty() || payload.size() % 2 == 0)
            return false;

        std::vector<int> result;
        for (std::size_t i = 0; i < payload.size(); i += 2)
        {
            if (i && payload[i - 1] != '+')
                return false;
            char key = payload[i];
            if (key >= 'a' && key <= 'z')
                key -= 'a' - 'A';
            if (!((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9')) ||
                std::ranges::find(result, key) != result.end())
                return false;
            result.push_back(key);
        }
        keycodes = std::move(result);
        return true;
    }

    int MouseClick(int x, int y)
    {
        const HWND window = GetForegroundWindow();
        if (window == nullptr)
        {
            WARM_LOGE("鼠标点击失败：无法获取前台窗口。");
            return -1;
        }

        RECT client_rect = {};
        if (GetClientRect(window, &client_rect) == FALSE)
        {
            WARM_LOGE("鼠标点击失败：无法获取游戏客户区，错误码：%lu。", GetLastError());
            return -1;
        }

        POINT click_position = {x, y};
        if (PtInRect(&client_rect, click_position) == FALSE)
        {
            WARM_LOGE("鼠标点击失败：坐标 (%d, %d) 超出游戏客户区。", x, y);
            return -1;
        }

        if (ClientToScreen(window, &click_position) == FALSE)
        {
            WARM_LOGE("鼠标点击失败：客户区坐标转换失败，错误码：%lu。", GetLastError());
            return -1;
        }

        if (SetCursorPos(click_position.x, click_position.y) == FALSE)
        {
            WARM_LOGE("鼠标点击失败：鼠标移动失败，错误码：%lu。", GetLastError());
            return -1;
        }

        INPUT inputs[2] = {};
        inputs[0].type = INPUT_MOUSE;
        inputs[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        inputs[1].type = INPUT_MOUSE;
        inputs[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;

        const UINT inserted_count = SendInput(2, inputs, sizeof(INPUT));
        if (inserted_count != 2)
        {
            const DWORD error_code = GetLastError();
            INPUT release_input = inputs[1];
            SendInput(1, &release_input, sizeof(INPUT));
            WARM_LOGE("鼠标点击失败：仅发送 %u/2 个输入事件，错误码：%lu。", inserted_count, error_code);
            return -1;
        }

        return 0;
    }

    bool WaitUntil(std::chrono::steady_clock::time_point deadline, std::stop_token stop)
    {
        if (!stop.stop_possible())
        {
            std::this_thread::sleep_until(deadline);
            return true;
        }
        // 同时用于节拍等待和按键保持。收到暂停请求后立即唤醒，仍执行松键逻辑。
        std::mutex mutex;
        std::unique_lock lock(mutex);
        std::condition_variable_any wake;
        wake.wait_until(lock, stop, deadline, [] { return false; });
        return !stop.stop_requested();
    }

    namespace
    {
        constexpr std::size_t MaxKeys = 0xFE;

        class Win32Output final : public KeyOutput
        {
        public:
            std::size_t Send(std::span<const int> keys, bool key_up) noexcept override
            {
                // 避免把谱面中的字母或 Tab 与用户正按住的系统修饰键组成快捷键。
                if (!key_up)
                {
                    for (int modifier : {VK_MENU, VK_CONTROL, VK_LWIN, VK_RWIN})
                        if (GetAsyncKeyState(modifier) & 0x8000)
                            return 0;
                }
                std::array<INPUT, MaxKeys> inputs;
                for (std::size_t i = 0; i < keys.size(); ++i)
                {
                    INPUT& event = inputs[i];
                    event = {};
                    event.type = INPUT_KEYBOARD;
                    event.ki.wVk = static_cast<WORD>(keys[i]);
                    event.ki.dwFlags = key_up ? KEYEVENTF_KEYUP : 0;
                    if (keys[i] == VK_UP || keys[i] == VK_DOWN)
                        event.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
                }
                return SendInput(static_cast<UINT>(keys.size()), inputs.data(), sizeof(INPUT));
            }
        };

        Win32Output SystemKeyboard;

        bool Exclusive(int key)
        {
            return key == VK_SHIFT || key == VK_TAB || key == VK_F10;
        }

        bool Conflicts(int a, int b)
        {
            return a == b || ((a == VK_UP || a == VK_DOWN) && (b == VK_UP || b == VK_DOWN));
        }
    }

    bool CanOverlap(std::span<const int> first, std::span<const int> second)
    {
        if (std::ranges::any_of(first, Exclusive) || std::ranges::any_of(second, Exclusive))
            return false;
        for (int a : first)
            for (int b : second)
                if (Conflicts(a, b))
                    return false;
        return true;
    }

    Keyboard::Keyboard(KeyOutput* output) : Output(output ? *output : SystemKeyboard)
    {
        // 在首次按下前分配好存储，出错或析构松键时无需再分配内存。
        Held.reserve(MaxKeys);
    }

    Keyboard::~Keyboard()
    {
        if (!ReleaseAll())
            WARM_LOGE("仍有 %zu 个按键未能释放。", Held.size());
    }

    Keyboard::Time Keyboard::NextRelease() const
    {
        Time next = Time::max();
        for (const auto& key : Held)
            next = std::min(next, key.Until);
        return next;
    }

    bool Keyboard::ReleaseDue(Time now)
    {
        std::array<int, MaxKeys> codes;
        std::size_t count = 0;
        for (auto it = Held.rbegin(); it != Held.rend(); ++it)
            if (it->Until <= now)
                codes[count++] = it->Code;

        // 部分松键成功时只重试剩余按键。持续失败则保留状态，供退出时再次清理。
        std::span<const int> pending(codes.data(), count);
        for (int attempt = 0; !pending.empty() && attempt < 2; ++attempt)
        {
            const auto sent = Output.Send(pending, true);
            for (int key : pending.first(sent))
                std::erase_if(Held, [key](const HeldKey& held) { return held.Code == key; });
            pending = pending.subspan(sent);
        }
        return pending.empty();
    }

    bool Keyboard::ReleaseAll()
    {
        return ReleaseDue(Time::max());
    }

    bool Keyboard::Press(std::span<const int> keys, Time until, std::stop_token stop)
    {
        if (keys.empty() || keys.size() > MaxKeys || stop.stop_requested())
            return false;
        std::array<bool, MaxKeys + 1> requested{};
        for (int key : keys)
        {
            if (key <= 0 || key > static_cast<int>(MaxKeys) || requested[key])
                return false;
            requested[key] = true;
        }

        // 重复触发同一个音时先松后按。修饰键和切换动作与其他动作互斥。
        const bool exclusive = std::ranges::any_of(keys, Exclusive) ||
                               std::ranges::any_of(Held, Exclusive, &HeldKey::Code);
        for (auto& key : Held)
            if (exclusive || std::ranges::any_of(keys, [&](int code) { return Conflicts(key.Code, code); }))
                key.Until = Time::min();
        if (!ReleaseDue(std::chrono::steady_clock::now()) || stop.stop_requested())
            return false;

        const auto sent = Output.Send(keys, false);
        for (int key : keys.first(sent))
            Held.push_back({key, until});
        if (sent != keys.size() || stop.stop_requested())
        {
            if (!ReleaseAll())
                WARM_LOGE("中断后的松键未全部成功。");
            return false;
        }
        return true;
    }

    int KeyCodeTap(const std::vector<int>& keycodes, int ms, std::stop_token stop)
    {
        if (ms < 0)
            return -1;
        if (stop.stop_requested())
            return 0;
        Keyboard keyboard;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        if (!keyboard.Press(keycodes, deadline, stop))
            return stop.stop_requested() ? 0 : -1;
        WaitUntil(deadline, stop);
        return keyboard.ReleaseAll() ? 0 : -1;
    }

    int KeyCodeTap(int keycode, int ms, std::stop_token stop)
    {
        return KeyCodeTap(std::vector<int>{keycode}, ms, stop);
    }

    int KeycodeInput(int keycode)
    {
        return KeyCodeTap(keycode, 0);
    }
}
