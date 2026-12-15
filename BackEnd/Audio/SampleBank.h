#pragma once

#include "Converter/ConversionPlan.h"

#include <filesystem>
#include <functional>
#include <span>
#include <stop_token>

namespace Audio
{
    inline constexpr int SampleRate = 48000;
    struct Frame
    {
        float Left, Right;
    };

    struct SampleFile
    {
        int Instrument;
        int Pitch;
        char Key;
        std::string Variant;
        std::filesystem::path Path;
        size_t LoopStart, LoopEnd;
    };

    struct Timbre
    {
        int AttackMs = 0;         // 起音到前 200 ms 局部峰值的 -6 dB
        int AudibleMs = 0;        // 末次超过峰值 -24 dB
        double TailShare = 0;     // 起音 250 ms 之后的能量占比
        double Brightness = 0;    // 归一化差分能量
        std::vector<float> Power; // 每 10 ms 的双声道均方值
    };

    struct Sample
    {
        SampleFile File;
        Timbre Tone;
        std::vector<Frame> Pcm;
    };

    // 仅索引本地独立音色，不读预制歌曲。按乐器分批解码，避免长驻整套 PCM。
    using Catalog = std::vector<SampleFile>;
    using Bank = std::vector<Sample>;
    Catalog ReadCatalog(const std::filesystem::path& root);
    Bank LoadBank(const Catalog& catalog, int id, std::stop_token stop = {});
    const Sample* Resolve(const Bank& bank, const Interpreter::ArrangedNote& note);

    struct MixStats
    {
        float Peak = 0;
        double Clarity = 0;
        double Articulation = 0;
        size_t Frames = 0;
    };
    struct Target
    {
        bool Lead = false;
        int DurationMs = 0;
    };
    using Sink = std::function<bool(std::span<const Frame>)>;

    // 评估和试听共用同一渲染器。targets 按原曲音符索引，试听时可留空。
    bool Mix(const Bank& bank, const Interpreter::ParamPlan& plan, std::span<const Target> targets, MixStats& stats,
             std::stop_token stop = {}, const Sink& sink = {});
}
