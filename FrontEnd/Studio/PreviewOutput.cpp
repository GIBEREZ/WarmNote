#include "PreviewOutput.h"
#include <windows.h>
#include <mmeapi.h>
#include <array>
#include <algorithm>

namespace FrontEnd
{
    namespace
    {
        // 独立的本地音频输出。只缓存几个 50 ms 块，取消时丢弃排队数据。
        class Output final
        {
            HWAVEOUT Device = nullptr;
            HANDLE Event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            struct Block
            {
                WAVEHDR Header{};
                std::vector<short> Pcm;
            };
            std::array<Block, 4> Queue;
            size_t Next = 0;
            bool Reclaim(WAVEHDR& header, std::stop_token stop) const
            {
                const auto deadline = GetTickCount64() + 3000;
                while (header.dwFlags & WHDR_INQUEUE)
                {
                    if (stop.stop_requested() || GetTickCount64() > deadline) return false;
                    WaitForSingleObject(Event, 20);
                }
                return !(header.dwFlags & WHDR_PREPARED) ||
                       waveOutUnprepareHeader(Device, &header, sizeof header) == MMSYSERR_NOERROR;
            }

          public:
            bool Open()
            {
                WAVEFORMATEX fmt{WAVE_FORMAT_PCM, 2, Audio::SampleRate, Audio::SampleRate * 4, 4, 16, 0};
                return Event &&
                       waveOutOpen(&Device, WAVE_MAPPER, &fmt, DWORD_PTR(Event), 0, CALLBACK_EVENT) == MMSYSERR_NOERROR;
            }
            bool Play(std::span<const Audio::Frame> frames, float gain, std::stop_token stop)
            {
                auto& block = Queue[Next++ % Queue.size()];
                auto& h = block.Header;
                if (!Reclaim(h, stop)) return false;
                block.Pcm.resize(2 * frames.size());
                auto out = block.Pcm.begin();
                const auto pcm = [gain](float x) { return short(std::clamp(x * gain, -32767.f, 32767.f)); };
                for (const auto& f : frames)
                {
                    *out++ = pcm(f.Left);
                    *out++ = pcm(f.Right);
                }
                h = {};
                h.lpData = reinterpret_cast<char*>(block.Pcm.data());
                h.dwBufferLength = DWORD(block.Pcm.size() * sizeof(short));
                return waveOutPrepareHeader(Device, &h, sizeof h) == MMSYSERR_NOERROR &&
                       waveOutWrite(Device, &h, sizeof h) == MMSYSERR_NOERROR;
            }
            bool Finish(std::stop_token stop)
            {
                for (auto& block : Queue)
                    if (!Reclaim(block.Header, stop)) return false;
                return true;
            }
            ~Output()
            {
                if (Device)
                {
                    waveOutReset(Device);
                    for (auto& block : Queue)
                        if (block.Header.dwFlags & WHDR_PREPARED)
                            waveOutUnprepareHeader(Device, &block.Header, sizeof(WAVEHDR));
                    waveOutClose(Device);
                }
                if (Event) CloseHandle(Event);
            }
        };

    }

    std::string Listen(const Audio::Catalog& catalog, const Arranger::Fit& row, std::stop_token stop)
    {
        const auto bank = Audio::LoadBank(catalog, row.Id, stop);
        if (stop.stop_requested()) return {};
        Output out;
        if (!out.Open()) return "无法打开本机音频设备";
        Audio::MixStats stats;
        // 按整曲峰值留出余量，不逐键归一化，保留每个音的强弱差。
        const float gain = 27000.f / std::max(.01f, row.Sound.Peak);
        if (!Audio::Mix(bank, row.Plan, {}, stats, stop, [&](auto pcm) { return out.Play(pcm, gain, stop); }) ||
            !out.Finish(stop))
            return "试听中断，请检查采样和音频设备";
        return "全曲试听完成";
    }

}
