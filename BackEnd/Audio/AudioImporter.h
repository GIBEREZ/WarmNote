#pragma once
#include "Midi/MidiSong.h"
#include <filesystem>
#include <span>
#include <stop_token>
#include <string>

namespace Audio
{
    constexpr int SampleRate = 12000;
    constexpr int MaxSeconds = 30 * 60;
    // 本机解码，成功后才替换输出，所有时间保留在同一条时间线上。
    std::string Import(const std::filesystem::path&, Interpreter::MidiSong&, std::stop_token stop = {});
    std::string Transcribe(std::span<const float> mono, Interpreter::MidiSong&, std::stop_token stop = {});
}
