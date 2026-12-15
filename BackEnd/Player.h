#pragma once

#include "Core.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <thread>

namespace BackEnd
{
    struct Track
    {
        std::filesystem::path Path;
        std::string Title;
        std::string Instrument;
        int Bpm = 0;
        int LengthMs = 0;
    };

    enum class StartResult
    {
        Started,
        GameMissing,
        NotForeground,
        HigherIntegrity,
        NoScore
    };

    // 调用方管理选曲和进度，演奏线程独占 MusicExtractor。切换前先停止并等待松键。
    class Player final
    {
      public:
        bool Select(const std::filesystem::path& path);
        StartResult Play(bool bringToFront);
        void Pause();
        void Seek(int position);
        std::optional<Core::PlaybackResult> Tick();
        bool Playing() const { return Worker.joinable(); }
        int Position() const;
        const Track& Current() const { return Song; }

      private:
        using Clock = std::chrono::steady_clock;
        Track Song;
        std::unique_ptr<Core::MusicExtractor> Extractor;
        HWND Game = nullptr;
        Clock::time_point Started;
        std::chrono::nanoseconds Offset{};
        std::atomic<Core::PlaybackResult> Result{Core::PlaybackResult::Stopped};
        // 最后声明以便析构时先请求停止并等待线程退出。
        std::jthread Worker;
    };
}
