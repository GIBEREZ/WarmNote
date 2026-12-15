#include "SampleBank.h"

#include <windows.h>
#include <roapi.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <cmath>
#include <cstring>
#include <fstream>

namespace Audio
{
    namespace
    {
        // 解包目录的格式固定为 RIFF PCM24 / 48 kHz，拒绝错位、截断及越界循环点。
        bool Decode(Sample& sample)
        {
            std::ifstream input(sample.File.Path, std::ios::binary | std::ios::ate);
            const auto length = input.tellg();
            if (length < 44 || length > 44 + SampleRate * 6 * 30) return false;
            input.seekg(0);
            unsigned char header[44];
            if (!input.read(reinterpret_cast<char*>(header), sizeof header)) return false;
            auto read = [&](int i)
            {
                uint32_t value;
                std::memcpy(&value, header + i, sizeof value);
                return value;
            };
            const unsigned channels = read(20) >> 16;
            const auto bytes = read(40);
            if (std::memcmp(header, "RIFF", 4) || std::memcmp(header + 8, "WAVEfmt ", 8) ||
                std::memcmp(header + 36, "data", 4) || read(16) != 16 || (read(20) & 0xffff) != 1 ||
                read(24) != SampleRate || (read(32) >> 16) != 24 || (channels != 1 && channels != 2) ||
                bytes != std::streamoff(length) - 44 || !bytes || bytes % (3 * channels))
                return false;
            const size_t frames = bytes / (3 * channels);
            if (sample.File.LoopEnd > frames || (sample.File.LoopEnd && sample.File.LoopStart >= sample.File.LoopEnd))
                return false;
            std::vector<unsigned char> raw(bytes);
            if (!input.read(reinterpret_cast<char*>(raw.data()), bytes)) return false;
            auto pcm = [](const unsigned char* p)
            {
                const int value = p[0] + p[1] * 256 + int(int8_t(p[2])) * 65536;
                return value / 8388608.f;
            };
            auto& tone = sample.Tone;
            sample.Pcm.resize(frames);
            Frame previous{};
            double total = 0, delta = 0;
            constexpr size_t step = SampleRate / 100;
            for (size_t start = 0; start < frames; start += step)
            {
                double energy = 0;
                const auto end = std::min(frames, start + step);
                for (size_t i = start; i < end; ++i)
                {
                    const auto* p = &raw[i * channels * 3];
                    const float l = pcm(p), r = channels == 2 ? pcm(p + 3) : l;
                    const float dl = l - previous.Left, dr = r - previous.Right;
                    delta += dl * dl + dr * dr;
                    energy += l * l + r * r;
                    sample.Pcm[i] = previous = {l, r};
                }
                total += energy;
                if (start >= 25 * step) tone.TailShare += energy;
                tone.Power.push_back(float(energy / (2 * (end - start))));
            }
            if (total < 1e-10) return false;
            tone.Brightness = std::sqrt(delta / (4 * total));
            tone.TailShare /= total;
            const auto& power = tone.Power;
            const auto peak = *std::max_element(power.begin(), power.begin() + std::min<size_t>(20, power.size()));
            const auto floor = *std::ranges::max_element(power) * .003981f;
            for (size_t i = 0; i < power.size(); ++i)
            {
                if (!tone.AttackMs && power[i] >= std::max(peak * .25f, floor)) tone.AttackMs = int(i * 10 + 5);
                if (power[i] >= floor) tone.AudibleMs = int((i + 1) * 10);
            }
            return true;
        }

        struct Apartment
        {
            HRESULT Result = RoInitialize(RO_INIT_MULTITHREADED);
            ~Apartment()
            {
                if (SUCCEEDED(Result))
                {
                    winrt::clear_factory_cache();
                    RoUninitialize();
                }
            }
        };
    }

    Catalog ReadCatalog(const std::filesystem::path& root)
    {
        namespace fs = std::filesystem;
        using namespace winrt::Windows::Data::Json;
        Catalog catalog;
        std::ifstream stream(root / "index.json", std::ios::binary | std::ios::ate);
        const auto size = stream.tellg();
        if (size <= 0 || size > 8 * 1024 * 1024) return {};
        std::string text(size_t(size), '\0');
        stream.seekg(0);
        if (!stream.read(text.data(), std::streamsize(size))) return {};
        Apartment apartment;
        try
        {
            if (text.starts_with("\xef\xbb\xbf")) text.erase(0, 3);
            const auto json = JsonObject::Parse(winrt::to_hstring(text));
            if (json.GetNamedNumber(L"sampleRate") != SampleRate || json.GetNamedNumber(L"bits") != 24) return {};
            const auto samples = json.GetNamedArray(L"samples");
            if (samples.Size() > 1024) return {};
            for (const auto& value : samples)
            {
                const auto entry = value.GetObject();
                const fs::path path(entry.GetNamedString(L"wav").c_str());
                if (path.empty() || *path.begin() != L"WAV" || path.extension() != L".wav" ||
                    path.native().find(L':') != std::wstring::npos || std::ranges::find(path, L"..") != path.end())
                    continue;
                const auto key = entry.GetNamedValue(L"key");
                const auto pitch = entry.GetNamedValue(L"nominalMidi");
                const auto loop = entry.GetNamedValue(L"loop");
                const auto pad = key.ValueType() == JsonValueType::String ? winrt::to_string(key.GetString()) : "";
                SampleFile file{int(entry.GetNamedNumber(L"id")),
                                pitch.ValueType() == JsonValueType::Number ? int(pitch.GetNumber()) : -1,
                                pad.size() == 1 ? pad.front() : '\0',
                                winrt::to_string(entry.GetNamedString(L"variant")),
                                root / path,
                                0,
                                0};
                if (loop.ValueType() == JsonValueType::Array)
                {
                    const auto points = loop.GetArray();
                    if (points.Size() != 2 || points.GetNumberAt(0) < 0 || points.GetNumberAt(1) > SampleRate * 30 ||
                        points.GetNumberAt(1) <= points.GetNumberAt(0))
                        continue;
                    file.LoopStart = size_t(points.GetNumberAt(0));
                    file.LoopEnd = size_t(points.GetNumberAt(1));
                }
                catalog.push_back(std::move(file));
            }
        }
        catch (const winrt::hresult_error&)
        {
            return {};
        }
        return catalog;
    }

    Bank LoadBank(const Catalog& catalog, int id, std::stop_token stop)
    {
        Bank bank;
        size_t total = 0;
        for (const auto& file : catalog)
        {
            if (stop.stop_requested()) return {};
            if (file.Instrument != id) continue;
            Sample sample{file, {}, {}};
            if (!Decode(sample)) continue;
            total += sample.Pcm.size();
            if (total > SampleRate * 600) return {};
            bank.push_back(std::move(sample));
        }
        return bank;
    }

    const Sample* Resolve(const Bank& bank, const Interpreter::ArrangedNote& note)
    {
        for (const auto& sample : bank)
        {
            const auto& file = sample.File;
            if (file.Instrument == MI_WINDFEATHER_DRUM)
            {
                if (file.Key == note.Key) return &sample;
                continue;
            }
            // 14 键小提琴和 21 键小提琴的同一个字母不一定对应同一音高。
            const auto variant = note.Tremolo ? "颤音" : file.Instrument == MI_ELECTRIC_GUITAR ? "清音" : "普通";
            if (file.Pitch == note.Pitch && file.Variant == variant) return &sample;
        }
        return nullptr;
    }
}
