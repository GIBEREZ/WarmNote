#include "Studio.h"
#include "Audio/AudioImporter.h"
#include "Arranger/Arranger.h"
#include "Arranger/Quantizer.h"
#include "Converter/MidiToParamConverter.h"
#include "Midi/MidiFileReader.h"
#include "Midi/MidiInterpreter.h"
#include "PathText.h"
#include "Instrument/InstrumentRegistry.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <limits>
#include <map>
#include <utility>

namespace BackEnd
{
    std::string Studio::Import(const std::filesystem::path& path, std::stop_token stop)
    {
        Interpreter::MidiFileReader reader;
        Interpreter::MidiFile file;
        Interpreter::MidiFileInterpreter interpreter;
        Interpreter::MidiSong song;
        const auto ext = path.extension().wstring();
        const bool audio = !_wcsicmp(ext.c_str(), L".wav") || !_wcsicmp(ext.c_str(), L".mp3");
        if (audio)
        {
            if (auto error = Audio::Import(path, song, stop); !error.empty()) return error;
        }
        else if (reader.Load(path, file, {.RecoverLastTrack = true}) != 0)
        {
            const auto& error = reader.GetLastError();
            return (error.TrackIndex ? "第 " + std::to_string(*error.TrackIndex + 1) + " 轨 · " : "") + error.Message;
        }
        else if (interpreter.Interpret(file, song) != 0)
            return interpreter.GetLastError().Message;
        if (song.Notes.empty())
            return "文件中没有可制谱的音符";
        // 一个音轨可以包含多个通道，速度轨等无音符轨只参与时间计算。
        std::map<std::pair<size_t, int>, std::vector<size_t>> groups;
        for (size_t i = 0; i < song.Notes.size(); ++i)
            groups[{song.Notes[i].TrackIndex, song.Notes[i].Channel}].push_back(i);
        std::vector<StudioPart> parts;
        for (auto& [key, notes] : groups)
        {
            using Interpreter::PartRole;
            auto name = song.TrackNames[key.first];
            std::ranges::transform(name, name.begin(), [](unsigned char c) {
                return c < 128 ? char(std::tolower(c)) : char(c);
            });
            const bool melody = (audio && key.second == 0) || name == "melody" || name == "lead" || name == "vocal" ||
                                name == "vocals" || name == "主旋律" || name == "人声";
            const bool bass = name == "bass" || name == "低音" || name == "贝斯";
            parts.push_back({key.first, key.second, std::move(notes), key.second != 9,
                             melody ? PartRole::Melody : bass ? PartRole::Bass : PartRole::Accompaniment});
        }

        Source = path;
        Midi = std::move(song);
        Parts = std::move(parts);
        AudioSource = audio;
        RecoveredTail = !audio && reader.RecoveredLastTrack();
        return {};
    }

    void Studio::SelectInstrument(int id)
    {
        if (id == Instrument || !::Instrument::Find(id)) return;
        Instrument = id;
        Settings.LayoutKeys = 0;
        Settings.Polyphony = 0;
        Settings.DrumEnabled = false;
        Settings.FluteTremolo = false;
    }

    std::vector<PreviewNote> Studio::Preview(bool original) const
    {
        std::vector<PreviewNote> notes;
        const bool drum = Instrument == MI_WINDFEATHER_DRUM;
        const bool preset = !original && drum && Settings.DrumBpm >= 30 && Settings.DrumBpm <= 300 &&
                            Midi.TimeDivision.Mode == Interpreter::MidiTimeDivisionMode::PPQN &&
                            Midi.TimeDivision.TicksPerQuarterNote && Grid >= 1 && Grid <= 16;
        const int bpm =
            preset ? Settings.DrumBpm * Grid
                   : Arranger::Quantizer::ResolveBpm(Midi.TempoFor(0), Settings.OutputBpm, Grid > 0 ? Grid : 4);
        const Arranger::Quantizer grid(std::max(1, bpm));
        size_t count = 0;
        for (const auto& part : Parts)
            if (part.Enabled(drum)) count += part.Notes.size();
        notes.reserve(count);
        for (size_t p = 0; p < Parts.size(); ++p)
        {
            if (!Parts[p].Enabled(drum)) continue;
            const auto& tempo = Midi.TempoFor(Parts[p].Track);
            for (const auto index : Parts[p].Notes)
            {
                const auto& note = Midi.Notes[index];
                if (preset)
                {
                    const auto start =
                        std::round(double(note.StartTick) * Grid / Midi.TimeDivision.TicksPerQuarterNote) * 60.0 /
                        std::max(1, bpm);
                    notes.push_back({start, start + .06, note.Pitch, p});
                    continue;
                }
                const auto us = tempo.TickToMicroseconds(note.StartTick);
                const double start = original || Grid <= 0 || bpm <= 0 ? us / 1e6 : grid.SlotIndex(us) * 60.0 / bpm;
                const double length = (tempo.TickToMicroseconds(note.EndTick) - us) / 1e6;
                notes.push_back({start, start + length, note.Pitch, p});
            }
        }
        return notes;
    }

    int Studio::Bpm() const
    {
        const auto& tempos = Midi.TempoFor(0).GetSegments();
        return tempos.empty() ? 0 : int(std::round(60000000.0 / tempos.front().MicrosecondsPerQuarterNote));
    }

    int Studio::DurationMs() const
    {
        return int(std::min<uint64_t>(std::numeric_limits<int>::max(), Midi.DurationMicroseconds / 1000));
    }

    Interpreter::MidiToParamOptions Studio::Options(Interpreter::MidiToParamOptions options, int grid) const
    {
        options.SongName = Utf8(Source.stem());
        options.GridDivisionsPerQuarter = grid > 0 ? grid : 4;
        options.Instrument = Instrument;
        options.IncludePercussion = true; // 第 10 通道导入时未选中，手动勾选才参与。
        options.Parts.emplace();
        for (size_t i = 0; i < Parts.size(); ++i)
            if (Parts[i].Enabled(Instrument == MI_WINDFEATHER_DRUM))
                options.Parts->push_back({Parts[i].Track, Parts[i].Channel, Parts[i].Role, i});
        return options;
    }

    std::string Studio::Analyze(Interpreter::ParamPlan& plan) const
    {
        return Arranger::Arrange(Midi, Options(Settings, Grid), plan);
    }

    std::string Studio::Export(const std::filesystem::path& path, Interpreter::MidiToParamReport& report) const
    {
        report = {};
        std::error_code ec;
        if (Source.empty() || _wcsicmp(path.extension().c_str(), L".param") != 0 ||
            std::filesystem::equivalent(Source, path, ec))
            return "请选择 MIDI 文件，并另存为 .param 琴谱";
        Interpreter::MidiToParamConverter converter;
        if (converter.Convert(Midi, path, Options(Settings, Grid), &report) != 0)
            return converter.GetLastError().Message;
        return {};
    }
}
