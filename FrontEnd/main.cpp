#include "OverlayWindow.h"
#include <exception>

// 启动迷你播放器，用户点击播放后才连接游戏演奏后端。
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int)
{
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
        return 1;
    int result = 1;
    try
    {
        FrontEnd::OverlayWindow app;
        result = app.Run(instance);
    }
    catch (const std::exception& e)
    {
        MessageBoxW(nullptr, RmlWin32::ConvertToUTF16(e.what()).c_str(), L"WarmNote", MB_OK | MB_ICONERROR);
    }
    CoUninitialize();
    return result;
}
