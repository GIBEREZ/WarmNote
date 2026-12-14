#include "Core.h"
#include "Log.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace Core
{
    int MusicExtractor::input(const std::string& record_name, const Score& score)
    {
        InputReady = false;
        InputRecordName.clear();
        StartBeatIndex = 0;

        // MusicExtractor保存谱面快照，之后的extract不依赖外部Score对象的生命周期。
        InputScore = score;
        if (!InputScore.GetLoadStatus())
        {
            WARM_LOGE("音乐提取器输入失败：琴谱尚未成功加载。");
            return -1;
        }
        if (record_name.empty())
        {
            WARM_LOGE("音乐提取器输入失败：记录名为空。");
            return -1;
        }
        if (InputScore.GetSmallBeat() <= 0 || InputScore.GetTicksPerBeat() <= 0 || InputScore.GetBpm() <= 0)
        {
            WARM_LOGE("音乐提取器输入失败：琴谱时间参数无效。");
            return -1;
        }

        const std::vector<Score::Beat>& beats = InputScore.GetBeats();
        const std::vector<std::string>& record_names = InputScore.GetRecordNames();
        const std::size_t beats_per_record = static_cast<std::size_t>(InputScore.GetSmallBeat());
        if (record_names.empty() || beats.size() != record_names.size() * beats_per_record)
        {
            WARM_LOGE("音乐提取器输入失败：琴谱记录索引无效。");
            return -1;
        }

        const auto record_position = std::find(record_names.begin(), record_names.end(), record_name);
        if (record_position != record_names.end())
        {
            const std::size_t record_index = static_cast<std::size_t>(std::distance(record_names.begin(), record_position));
            StartBeatIndex = record_index * beats_per_record;
            InputRecordName = record_name;
            InputReady = true;
            return 0;
        }

        WARM_LOGE("音乐提取器输入失败：找不到记录 %s。", record_name.c_str());
        return -1;
    }

    int MusicExtractor::extract(const std::string& end_record_name)
    {
        PlaybackOptions options;
        options.Game = GetForegroundWindow();
        return extract(options, end_record_name) == PlaybackResult::Completed ? 0 : -1;
    }

    std::chrono::nanoseconds MusicExtractor::Duration() const
    {
        if (!InputReady)
            return {};
        const auto count = InputScore.GetBeats().size() - StartBeatIndex;
        return std::chrono::nanoseconds(std::llround(count * 60000000000.0L / InputScore.GetBpm()));
    }

    PlaybackResult MusicExtractor::extract(const PlaybackOptions& options, const std::string& end_record_name)
    {
        if (!InputReady)
        {
            WARM_LOGE("音乐提取器运行失败：请先成功调用input。");
            return PlaybackResult::Failed;
        }

        const std::vector<Score::Beat>& beats = InputScore.GetBeats();
        const std::vector<std::string>& record_names = InputScore.GetRecordNames();
        const int ticks_per_beat = InputScore.GetTicksPerBeat();
        const int bpm = InputScore.GetBpm();
        const int action_duration_ms = InputScore.GetBeatDurationMs();
        const std::size_t beats_per_record = static_cast<std::size_t>(InputScore.GetSmallBeat());
        if (StartBeatIndex >= beats.size() || beats_per_record == 0 || record_names.empty() || beats.size() != record_names.size() * beats_per_record || ticks_per_beat <= 0 || bpm <= 0 || action_duration_ms < 0)
        {
            WARM_LOGE("音乐提取器运行失败：运行状态或时间参数无效。");
            return PlaybackResult::Failed;
        }

        std::size_t end_beat_index = beats.size();
        if (!end_record_name.empty())
        {
            const auto record_position = std::find(record_names.begin(), record_names.end(), end_record_name);
            if (record_position == record_names.end())
            {
                WARM_LOGE("音乐提取器运行失败：找不到结束记录 %s。", end_record_name.c_str());
                return PlaybackResult::Failed;
            }

            const std::size_t record_index = static_cast<std::size_t>(std::distance(record_names.begin(), record_position));
            end_beat_index = (record_index + 1) * beats_per_record;
            if (end_beat_index <= StartBeatIndex || end_beat_index > beats.size())
            {
                WARM_LOGE("音乐提取器运行失败：结束记录 %s 位于起始记录 %s 之前。", end_record_name.c_str(), InputRecordName.c_str());
                return PlaybackResult::Failed;
            }
        }

        // 按下与松开共用同一时间轴，长音不会阻塞下一拍。
        using Clock = std::chrono::steady_clock;
        using namespace std::chrono_literals;
        Control::Keyboard keyboard(options.Output);
        const long double ns_per_tick = 60000000000.0L / (static_cast<long double>(bpm) * ticks_per_beat);
        const auto start = options.Started == Clock::time_point{} ? Clock::now() : options.Started;
        const auto begin = start - options.Offset;
        const auto offsetAt = [&](std::size_t beat, int tick) {
            const auto ticks = static_cast<std::int64_t>(beat - StartBeatIndex) * ticks_per_beat + tick;
            return std::chrono::nanoseconds(std::llround(ticks * ns_per_tick));
        };
        const auto active = [&]() {
            if (options.Game)
                return GetForegroundWindow() == options.Game;
            return options.Output && options.Output->Active();
        };
        const auto wait = [&](Clock::time_point target) {
            for (;;)
            {
                if (options.Stop.stop_requested())
                    return PlaybackResult::Stopped;
                const auto now = Clock::now();
                const auto release = keyboard.NextRelease();
                const bool holding = release != Clock::time_point::max();
                if (holding && !active())
                    return PlaybackResult::FocusLost;
                if (!keyboard.ReleaseDue(now))
                    return PlaybackResult::Failed;
                if (now >= target)
                    return PlaybackResult::Completed;

                // 持键期间主动检查失焦，命令行没有界面轮询线程。
                auto wake = std::min(target, release <= now ? keyboard.NextRelease() : release);
                if (holding)
                    wake = std::min(wake, now + 15ms);
                if (!Control::WaitUntil(wake, options.Stop))
                    return PlaybackResult::Stopped;
            }
        };
        const auto play = [&]() {
            for (std::size_t i = StartBeatIndex; i < end_beat_index; ++i)
            {
                for (const auto& action : beats[i])
                {
                    const auto offset = offsetAt(i, action.OffsetTick);
                    if (offset < options.Offset)
                        continue;
                    const auto ready = wait(begin + offset);
                    if (ready != PlaybackResult::Completed)
                        return ready;

                    // 真实输入必须有前台目标。只在按下前检查，松键不依赖前台状态。
                    if (!active() || (options.Game && !IsProcessWindow(options.Game, NIKKI_WINDOW)))
                        return PlaybackResult::FocusLost;

                    const auto until = Clock::now() + std::chrono::milliseconds(action.Stroke.DurationMs);
                    if (!keyboard.Press(action.Stroke.Keys, until, options.Stop))
                    {
                        if (options.Stop.stop_requested())
                            return PlaybackResult::Stopped;
                        WARM_LOGE("记录 %s 的 %s 执行失败。", action.RecordName.c_str(), action.ActionType.c_str());
                        return PlaybackResult::Failed;
                    }
                }
            }
            return wait(begin + offsetAt(end_beat_index, 0));
        };

        const auto result = play();
        // 结束记录、暂停、切歌、跳转、失焦或发送失败时，统一截断未结束的长音。
        return keyboard.ReleaseAll() ? result : PlaybackResult::Failed;
    }
}
