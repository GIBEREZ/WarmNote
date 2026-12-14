#include "Core.h"
#include "Log.h"
#include "Score.h"

#include <cstdio>
#include <filesystem>

#include <Windows.h>

namespace
{
    std::stop_source playback_stop;

    BOOL WINAPI InterruptPlayback(DWORD event)
    {
        if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT)
            return FALSE;
        playback_stop.request_stop();
        return TRUE;
    }
}

int main()
{
    SetConsoleOutputCP(CP_UTF8);

    const std::filesystem::path score_path = std::filesystem::path(__FILE__).parent_path().parent_path() / L"score" / L"旋转不停的八音盒-指弹.param";
    Score score;
    if (score.Load(score_path) != 0 || score.GetRecordNames().empty())
    {
        WARM_LOGE("自动弹琴启动失败：无法加载示例琴谱。");
        return 1;
    }

    Core::MusicExtractor extractor;
    if (extractor.input(score.GetRecordNames().front(), score) != 0)
    {
        WARM_LOGE("自动弹琴启动失败：无法设置音谱运行起点。");
        return 2;
    }

    // 前台检测成功后，才允许MusicExtractor向游戏发送演奏按键。
    if (Core::NIKKI_FrontDeskCheck() != 0)
    {
        WARM_LOGE("自动弹琴启动失败：无法将无限暖暖切换到前台。");
        return 3;
    }

    if (!SetConsoleCtrlHandler(InterruptPlayback, TRUE))
    {
        WARM_LOGE("无法注册演奏中断处理。");
        return 4;
    }
    std::printf("开始演奏：《%s》\n", score.GetName().c_str());
    const auto result = extractor.extract({GetForegroundWindow(), playback_stop.get_token()}, {});
    SetConsoleCtrlHandler(InterruptPlayback, FALSE);
    if (result == Core::PlaybackResult::Stopped)
    {
        std::printf("已停止演奏。\n");
        return 0;
    }
    if (result != Core::PlaybackResult::Completed)
    {
        WARM_LOGE("自动弹琴执行失败：《%s》未能完整演奏。", score.GetName().c_str());
        return 4;
    }

    std::printf("演奏完成：《%s》\n", score.GetName().c_str());
    return 0;
}
