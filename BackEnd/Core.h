#pragma once

#include "Control.h"
#include "GameWindow.h"
#include "Score.h"

#include <chrono>
#include <stop_token>
#include <string>

namespace Core
{
    enum class PlaybackResult
    {
        Completed,
        Stopped,
        FocusLost,
        Failed
    };

    struct PlaybackOptions
    {
        HWND Game = nullptr;
        std::stop_token Stop;
        std::chrono::nanoseconds Offset{};
        std::chrono::steady_clock::time_point Started{};
        Control::KeyOutput* Output = nullptr; // 默认使用系统键盘，离线测试可传入事件记录器。
    };

    class MusicExtractor
    {
      public:
        // 绑定琴谱，并将指定记录名作为运行起点。
        int input(const std::string& record_name, const Score& score);
        // 从input指定的记录开始运行；传入结束记录名时，执行完该记录后停止。
        int extract(const std::string& end_record_name = {});
        // 从指定时间继续，只有目标游戏在前台时才能触发新动作。
        PlaybackResult extract(const PlaybackOptions& options, const std::string& end_record_name);
        std::chrono::nanoseconds Duration() const;

      private:
        Score InputScore;               // 保存独立的谱面快照，避免外部卸载影响当前运行。
        std::string InputRecordName;    // 当前作为起点的记录名。
        std::size_t StartBeatIndex = 0; // 起始记录第一拍在Beats中的下标。
        bool InputReady = false;        // input是否已经成功绑定。
    };
}
