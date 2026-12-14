#pragma once


#include "ScoreFormat.h"
#include "Control.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// Score负责把WarmNote谱面文件加载成内存中的分段、小节和动作模型。
class Score
{
public:
    // 保留原始载荷供查看，播放使用加载时已校验的按键。
    struct BeatAction
    {
        // 当前动作在这一拍内的执行位置。
        int OffsetTick = 0;
        // 动作来源的谱面记录名，例如part1_001。
        std::string RecordName;
        // 动作类型，例如 KeyCodeInput 或 Hold。
        std::string ActionType;
        // 动作的原始载荷，例如V+H；具体解析规则由对应动作模块决定。
        std::string Payload;
        Control::KeyStroke Stroke;
    };

    // 一拍可以包含多个先后或同时发生的动作，空Beat表示休止。
    using Beat = std::vector<BeatAction>;

    int Load(const std::filesystem::path& path);
    int unLoad();

    std::string GetName() const;
    std::string GetMI_Type() const;
    int GetInstrumentId() const { return MI_Type; }
    const std::string& GetLayout() const { return Layout; }
    bool GetLoadStatus() const;
    std::uint32_t GetDurationMs() const;
    int GetVersion() const;
    int GetPhrase() const;
    int GetSegment() const;
    int GetBpm() const;
    int GetSmallBeat() const;
    int GetTimeSignatureDenominator() const;
    int GetBeatDurationMs() const;
    int SetTicksPerBeat(int ticks_per_beat);
    int GetTicksPerBeat() const;
    const std::vector<Beat>& GetBeats() const;
    const std::vector<std::string>& GetRecordNames() const;
private:
    std::string Name;               // 乐谱名
    std::filesystem::path Path;     // 乐谱文件地址
    int MI_Type = 0;                    // 演奏乐器类型
    std::string Layout;
    std::uint32_t DurationMs = 0;       // 乐谱时长
    int Version = 0;                    // 版本
    int Phrase = 0;                     // 音谱段落数
    int Segment = 0;                    // 小节数
    int Bpm = 0;                        // 每分钟节拍数
    int SmallBeat = 0;                  // 小节拍
    int TimeSignatureDenominator = 0;   // 拍号分母
    int BeatDurationMs = 0;             // 节拍时长
    int TicksPerBeat = 480;               // 每拍的Tick数，默认为480，可根据MIDI时间基准调整

    std::vector<Beat> Beats;                // 按整首歌的播放顺序连续保存每一拍。
    std::vector<std::string> RecordNames;   // 按谱面顺序保存每条记录名，包括只有休止拍的记录。
    bool LoadStatus = false;                        // 谱面加载状态
};
