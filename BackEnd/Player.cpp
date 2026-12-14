#include "Player.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace BackEnd
{
    bool Player::Select(const std::filesystem::path& path)
    {
        Pause();
        Score score;
        if (score.Load(path) != 0 || score.GetRecordNames().empty())
            return false;
        auto extractor = std::make_unique<Core::MusicExtractor>();
        if (extractor->input(score.GetRecordNames().front(), score) != 0)
            return false;
        const auto duration = std::chrono::ceil<std::chrono::milliseconds>(extractor->Duration()).count();
        if (duration <= 0 || duration > std::numeric_limits<int>::max())
            return false;
        Song = {path, score.GetName(), score.GetMI_Type(),
                int(std::round(score.GetBpm() * 4.0 / score.GetTimeSignatureDenominator())), int(duration)};
        Extractor = std::move(extractor);
        Offset = {};
        return true;
    }

    StartResult Player::Play(bool bringToFront)
    {
        if (!Extractor)
            return StartResult::NoScore;
        if (Playing())
            return StartResult::Started;

        Game = GetForegroundWindow();
        if (!Core::IsProcessWindow(Game, Core::NIKKI_WINDOW))
            Game = Core::FindProcessWindow(Core::NIKKI_WINDOW);
        if (!Game)
            return StartResult::GameMissing;
        // SendInput 的返回值不能确认游戏是否收到按键，必须在启动计时之前检查。
        if (Core::HasHigherIntegrity(Game))
            return StartResult::HigherIntegrity;
        if (GetForegroundWindow() != Game)
        {
            // 只有用户主动点击播放才允许切换前台。切歌、拖动进度、循环均不抢焦点。
            if (bringToFront)
                Core::SwitchToWindow(Game);
            if (GetForegroundWindow() != Game || !Core::IsProcessWindow(Game, Core::NIKKI_WINDOW))
                return StartResult::NotForeground;
        }

        if (Offset >= Extractor->Duration())
            Offset = {};
        Result = Core::PlaybackResult::Stopped;
        Started = Clock::now();
        Worker = std::jthread([this](std::stop_token stop) {
            try
            {
                Result = Extractor->extract({Game, stop, Offset, Started}, {});
            }
            catch (...)
            {
                Result = Core::PlaybackResult::Failed;
            }
        });
        return StartResult::Started;
    }

    int Player::Position() const
    {
        const auto elapsed = Playing() ? Clock::now() - Started : Clock::duration::zero();
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Offset + elapsed);
        return int(std::min<long long>(Song.LengthMs, ms.count()));
    }

    void Player::Pause()
    {
        if (!Playing())
            return;
        const auto elapsed = Clock::now() - Started;
        Worker.request_stop();
        Worker.join();
        Offset = std::min(Extractor->Duration(), Offset + std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed));
    }

    void Player::Seek(int position)
    {
        Pause();
        Offset = std::chrono::milliseconds(std::clamp(position, 0, Song.LengthMs));
    }

    std::optional<Core::PlaybackResult> Player::Tick()
    {
        if (!Playing())
            return {};
        auto result = Result.load();
        if (GetForegroundWindow() != Game)
            result = Core::PlaybackResult::FocusLost;
        else if (result == Core::PlaybackResult::Stopped)
            return {};
        Pause();
        if (result == Core::PlaybackResult::Completed)
            Offset = {};
        return result;
    }
}
