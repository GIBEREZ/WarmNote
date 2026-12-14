#include "AudioImporter.h"

#include <Windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <algorithm>

namespace Audio
{
    namespace
    {
        using Microsoft::WRL::ComPtr;
        struct Runtime
        {
            HRESULT Com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            HRESULT Media = SUCCEEDED(Com) || Com == RPC_E_CHANGED_MODE ? MFStartup(MF_VERSION) : Com;
            ~Runtime()
            {
                if (SUCCEEDED(Media)) MFShutdown();
                if (SUCCEEDED(Com)) CoUninitialize();
            }
        };

        // 逐包解码，跨包保留分数相位，44.1 / 48 kHz 等采样率均不累计舍入误差。
        struct Downmix
        {
            UINT32 Rate = 0, Channels = 0, Filled = 0;
            double Sum = 0;
            std::vector<float> Samples;

            bool Append(const short* data, size_t size)
            {
                if (size % Channels) return false;
                for (size_t i = 0; i < size; i += Channels)
                {
                    const double value = (int(data[i]) + data[i + Channels - 1]) / 65536.;
                    UINT32 left = SampleRate;
                    while (left)
                    {
                        const auto n = std::min(left, Rate - Filled);
                        Sum += n * value;
                        left -= n;
                        Filled += n;
                        if (Filled == Rate)
                        {
                            if (Samples.size() >= SampleRate * MaxSeconds) return false;
                            Samples.push_back(float(Sum / Rate));
                            Filled = 0;
                            Sum = 0;
                        }
                    }
                }
                return true;
            }
        };

        std::string Decode(const std::filesystem::path& file, Downmix& pcm, std::stop_token stop)
        {
            Runtime runtime;
            if (FAILED(runtime.Media)) return "系统音频解码组件不可用，请检查 Windows 媒体功能";
            ComPtr<IMFByteStream> stream;
            ComPtr<IMFSourceReader> reader;
            constexpr DWORD audio = DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
            if (FAILED(MFCreateFile(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST,
                    MF_FILEFLAGS_NONE, file.c_str(), &stream)) ||
                FAILED(MFCreateSourceReaderFromByteStream(stream.Get(), nullptr, &reader)))
                return "无法打开音频，请检查文件是否完整";
            ComPtr<IMFMediaType> type;
            if (FAILED(MFCreateMediaType(&type)) ||
                FAILED(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio)) ||
                FAILED(type->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM)) ||
                FAILED(type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16)) ||
                FAILED(reader->SetCurrentMediaType(audio, nullptr, type.Get())) ||
                FAILED(reader->GetCurrentMediaType(audio, type.ReleaseAndGetAddressOf())))
                return "无法解码，请使用 PCM WAV 或 MP3";
            UINT32 bits = 0;
            type->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &pcm.Rate);
            type->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &pcm.Channels);
            type->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bits);
            if (bits != 16 || pcm.Rate < 8000 || pcm.Rate > 192000 || !pcm.Channels || pcm.Channels > 2)
                return "仅支持单声道或双声道音频（8～192 kHz）";
            while (!stop.stop_requested())
            {
                DWORD flags{};
                ComPtr<IMFSample> sample;
                if (FAILED(reader->ReadSample(audio, 0, nullptr, &flags, nullptr, &sample)) ||
                    (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)))
                    return "音频数据损坏或中途改变了采样格式";
                if (sample)
                {
                    ComPtr<IMFMediaBuffer> buffer;
                    BYTE* data = nullptr;
                    DWORD length{};
                    if (FAILED(sample->ConvertToContiguousBuffer(&buffer)) ||
                        FAILED(buffer->Lock(&data, nullptr, &length)))
                        return "读取音频数据失败";
                    const bool valid = !(length % sizeof(short)) &&
                        pcm.Append(reinterpret_cast<const short*>(data), length / sizeof(short));
                    buffer->Unlock();
                    if (!valid) return "音频帧不完整或超过 30 分钟";
                }
                if (flags & MF_SOURCE_READERF_ENDOFSTREAM) return {};
            }
            return "已取消音频分析";
        }
    }

    std::string Import(const std::filesystem::path& path, Interpreter::MidiSong& song, std::stop_token stop)
    {
        if (stop.stop_requested()) return "已取消音频分析";
        std::error_code ec;
        if (!std::filesystem::is_regular_file(path, ec)) return "无法读取音频文件";
        Downmix pcm;
        if (auto error = Decode(path, pcm, stop); !error.empty()) return error;
        return Transcribe(pcm.Samples, song, stop);
    }
}
