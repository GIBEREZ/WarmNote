#pragma once

#include <Windows.h>

namespace Core
{
    inline constexpr char NIKKI_WINDOW[] = "X6Game-Win64-Shipping.exe";

    // 判断指定窗口是否属于给定进程名，可传入游戏或其他进程的文件名。
    bool IsProcessWindow(HWND window, const char* process_name);
    // 根据给定进程名查找对应的可见顶层窗口。
    HWND FindProcessWindow(const char* process_name);
    // 在发出按键前比较 Windows 完整性级别。仅在确认目标权限更高时返回 true。
    bool HasHigherIntegrity(HWND window);
    // 将任意有效顶层窗口切换到前台。
    bool SwitchToWindow(HWND window);

    int NIKKI_FrontDeskCheck();
}
