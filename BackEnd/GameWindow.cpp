#include "GameWindow.h"
#include "Log.h"

#include <chrono>
#include <cstring>
#include <thread>

namespace Core
{
    bool IsProcessWindow(HWND window, const char* process_name)
    {
        if (window == nullptr || process_name == nullptr || process_name[0] == '\0')
        {
            return false;
        }

        DWORD process_id = 0;
        GetWindowThreadProcessId(window, &process_id);
        if (process_id == 0)
        {
            return false;
        }

        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_id);
        if (process == nullptr)
        {
            return false;
        }

        char process_path[32768] = {};
        DWORD process_path_size = sizeof(process_path);
        const BOOL query_result = QueryFullProcessImageNameA(process, 0, process_path, &process_path_size);
        CloseHandle(process);
        if (query_result == FALSE)
        {
            return false;
        }

        const char* file_name = std::strrchr(process_path, '\\');
        file_name = file_name == nullptr ? process_path : file_name + 1;
        return _stricmp(file_name, process_name) == 0;
    }

    HWND FindProcessWindow(const char* process_name)
    {
        if (process_name == nullptr || process_name[0] == '\0')
        {
            return nullptr;
        }

        struct WindowSearchContext
        {
            const char* ProcessName;
            HWND Window;
        };

        WindowSearchContext context = {process_name, nullptr};
        EnumWindows(
            [](HWND window, LPARAM parameter) -> BOOL
            {
                auto* search_context = reinterpret_cast<WindowSearchContext*>(parameter);
                if (IsWindowVisible(window) != FALSE && IsProcessWindow(window, search_context->ProcessName))
                {
                    search_context->Window = window;
                    return FALSE;
                }

                return TRUE;
            },
            reinterpret_cast<LPARAM>(&context));
        return context.Window;
    }

    namespace
    {
        bool ReadIntegrity(HANDLE process, DWORD& level)
        {
            HANDLE token = nullptr;
            if (!OpenProcessToken(process, TOKEN_QUERY, &token)) return false;
            alignas(TOKEN_MANDATORY_LABEL) BYTE data[sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE]{};
            DWORD bytes = 0;
            const BOOL ok = GetTokenInformation(token, TokenIntegrityLevel, data, sizeof(data), &bytes);
            CloseHandle(token);
            if (!ok) return false;
            const auto sid = reinterpret_cast<TOKEN_MANDATORY_LABEL*>(data)->Label.Sid;
            const auto count = *GetSidSubAuthorityCount(sid);
            if (!count) return false;
            level = *GetSidSubAuthority(sid, count - 1);
            return true;
        }
    }

    bool HasHigherIntegrity(HWND window)
    {
        DWORD pid = 0;
        if (!GetWindowThreadProcessId(window, &pid)) return false;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process) return false;
        DWORD target = 0, current = 0;
        const bool known = ReadIntegrity(process, target) && ReadIntegrity(GetCurrentProcess(), current);
        CloseHandle(process);
        return known && target > current;
    }

    bool SwitchToWindow(HWND window)
    {
        if (window == nullptr)
        {
            return false;
        }

        if (IsIconic(window) != FALSE)
        {
            ShowWindow(window, SW_RESTORE);
        }

        const HWND foreground_window = GetForegroundWindow();
        const DWORD current_thread_id = GetCurrentThreadId();
        const DWORD foreground_thread_id =
            foreground_window == nullptr ? 0 : GetWindowThreadProcessId(foreground_window, nullptr);
        const DWORD nikki_thread_id = GetWindowThreadProcessId(window, nullptr);
        const bool attached_foreground = foreground_thread_id != 0 && foreground_thread_id != current_thread_id &&
                                         AttachThreadInput(current_thread_id, foreground_thread_id, TRUE) != FALSE;
        const bool attached_nikki = nikki_thread_id != 0 && nikki_thread_id != current_thread_id &&
                                    nikki_thread_id != foreground_thread_id &&
                                    AttachThreadInput(current_thread_id, nikki_thread_id, TRUE) != FALSE;

        BringWindowToTop(window);
        const bool switch_result = SetForegroundWindow(window) != FALSE;
        SetFocus(window);

        if (attached_nikki)
        {
            AttachThreadInput(current_thread_id, nikki_thread_id, FALSE);
        }
        if (attached_foreground)
        {
            AttachThreadInput(current_thread_id, foreground_thread_id, FALSE);
        }

        return switch_result;
    }

    int NIKKI_FrontDeskCheck()
    {
        constexpr int max_check_count = 3;
        constexpr auto retry_interval = std::chrono::milliseconds(300);

        for (int check_count = 1; check_count <= max_check_count; ++check_count)
        {
            if (IsProcessWindow(GetForegroundWindow(), NIKKI_WINDOW))
            {
                return 0;
            }

            if (check_count == max_check_count)
            {
                break;
            }

            HWND nikki_window = FindProcessWindow(NIKKI_WINDOW);
            if (nikki_window == nullptr)
            {
                WARM_LOGE("无限暖暖前台检测失败：未找到游戏窗口，第 %d/%d 次。", check_count, max_check_count);
            }
            else if (!SwitchToWindow(nikki_window))
            {
                WARM_LOGE("无限暖暖前台切换失败，第 %d/%d 次。", check_count, max_check_count);
            }

            std::this_thread::sleep_for(retry_interval);
        }

        WARM_LOGE("无限暖暖前台检测失败：共检测 %d 次。", max_check_count);
        return -1;
    }
}
