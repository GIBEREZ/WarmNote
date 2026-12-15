#include "ParamWriter.h"
#include "Instrument/InstrumentRegistry.h"
#include "Score.h"

#include <windows.h>
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>

namespace Interpreter
{
    namespace
    {
        namespace fs = std::filesystem;

        // 在同目录完成写入和回读，最后一步才替换目标，避免旧谱被截断。
        ParamWriteResult Save(const fs::path& path, const std::string& text, size_t slots, size_t count)
        {
            std::error_code ec;
            const auto directory = path.has_parent_path() ? path.parent_path() : fs::path(L".");
            fs::create_directories(directory, ec);
            if (ec) return ParamWriteResult::DirectoryFailed;
            if (fs::is_directory(path, ec)) return ParamWriteResult::OpenFailed;

            wchar_t temp[MAX_PATH]{};
            if (!GetTempFileNameW(directory.c_str(), L"wnp", 0, temp)) return ParamWriteResult::OpenFailed;
            struct Cleanup
            {
                const wchar_t* Path;
                ~Cleanup()
                {
                    if (Path) DeleteFileW(Path);
                }
            } cleanup{temp};
            std::ofstream file(temp, std::ios::binary | std::ios::trunc);
            if (!file) return ParamWriteResult::OpenFailed;
            file.write(text.data(), static_cast<std::streamsize>(text.size()));
            file.close();
            if (!file) return ParamWriteResult::WriteFailed;

            Score score;
            if (score.Load(temp) != 0 || score.GetBeats().size() != slots) return ParamWriteResult::ValidationFailed;
            size_t actual = 0;
            for (const auto& beat : score.GetBeats())
                for (const auto& action : beat)
                    // 横笛颤音的 Shift 是修饰键，不是第二个音。
                    actual += action.ActionType == "Tremolo" ? 1 : action.Stroke.Keys.size();
            if (actual != count) return ParamWriteResult::ValidationFailed;
            if (!MoveFileExW(temp, path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                return ParamWriteResult::WriteFailed;
            cleanup.Path = nullptr;
            return ParamWriteResult::Success;
        }

        // 一格内时长相同的按键写成和弦。不同的长按时长分到并行动作块，独立松键。
        void WriteRecord(std::ostream& out, size_t section, size_t index, int width,
                         std::span<const ArrangedNote> notes, std::string_view drumKeys)
        {
            using Block = std::vector<std::string>;
            Block tremolo(width, "-");
            bool has_tremolo = false;
            std::vector<std::map<int, std::string>> beats(width);
            for (const auto& note : notes)
            {
                if (note.Tremolo)
                {
                    tremolo[note.Slot % width] = note.Key + std::string("@") + std::to_string(note.HoldMs);
                    has_tremolo = true;
                }
                else
                    beats[note.Slot % width][note.HoldMs] += note.Key;
            }

            const auto order = drumKeys.empty() ? Instrument::SCORE_KEYS : drumKeys;
            Block taps(width, "-");
            bool has_taps = false;
            std::vector<Block> holds;
            for (int i = 0; i < width; ++i)
            {
                size_t lane = 0;
                for (const auto& [ms, keys] : beats[i])
                {
                    std::string chord;
                    for (char key : order)
                        if (keys.find(key) != keys.npos)
                        {
                            if (!chord.empty()) chord += '+';
                            chord += key;
                        }
                    if (ms)
                    {
                        if (lane == holds.size()) holds.emplace_back(width, "-");
                        holds[lane++][i] = chord + "@" + std::to_string(ms);
                    }
                    else
                    {
                        taps[i] = chord;
                        has_taps = true;
                    }
                }
            }

            const bool short_block = has_taps || (holds.empty() && !has_tremolo);
            out << holds.size() + short_block + has_tremolo << " part" << section << '_' << std::setw(3)
                << std::setfill('0') << index << " : ";
            auto block = [&](const char* action, const Block& values)
            {
                out << action << ' ' << width;
                for (const auto& value : values)
                    out << ' ' << value;
            };
            if (short_block) block(drumKeys.empty() ? "KeyCodeInput" : "Drum", taps);
            for (size_t i = 0; i < holds.size(); ++i)
            {
                if (short_block || i) out << "; ";
                block("Hold", holds[i]);
            }
            if (has_tremolo)
            {
                if (short_block || !holds.empty()) out << "; ";
                block("Tremolo", tremolo);
            }
            out << '\n';
        }
    }

    ParamWriteResult WriteArrangedParam(const fs::path& path, const MidiToParamOptions& options, const ParamPlan& plan)
    {
        const auto* profile = Instrument::Find(options.Instrument);
        if (!profile) return ParamWriteResult::InvalidKeys;
        const auto* layout = options.LayoutKeys ? profile->FindLayout(options.LayoutKeys) : profile->DefaultLayout();
        const auto drumKeys = options.DrumEnabled ? profile->DrumKeys() : std::string{};
        if (!layout && drumKeys.size() != 4 && drumKeys.size() != 8) return ParamWriteResult::InvalidKeys;
        const std::string_view layoutText = layout ? layout->Keys : "-";
        const auto& report = plan.Report;
        const int width = options.SlotsPerRecord;
        if (width <= 0 || width > 64 || options.RecordsPerSection <= 0 || report.OutputBpm <= 0 ||
            options.GridDivisionsPerQuarter <= 0 || options.GridDivisionsPerQuarter > 16 ||
            options.SongName.find_first_not_of(" \t") == std::string::npos ||
            options.SongName.find_first_of("\r\n\0", 0, 3) != std::string::npos)
            return ParamWriteResult::ValidationFailed;
        for (const auto& note : plan.Notes)
        {
            const auto action = note.Tremolo       ? "Tremolo"
                                : note.HoldMs      ? "Hold"
                                : drumKeys.empty() ? "KeyCodeInput"
                                                   : "Drum";
            if (note.Slot >= plan.SlotCount || (note.Tremolo && note.HoldMs <= 0) ||
                !profile->AllowsKey(layoutText, action, {&note.Key, 1}))
                return ParamWriteResult::InvalidKeys;
        }

        std::ostringstream out;
        out << "name " << options.SongName << '\n'
            << "duration_ms " << report.DurationMilliseconds << '\n'
            << "instrument " << options.Instrument << '\n'
            << SCORE_MAGIC << '\n'
            << SCORE_VERSION << ' ' << report.SectionCount << ' ' << report.RecordCount << "\n\n"
            << "# 由 WarmNote 写出。\n"
            << "meta " << report.OutputBpm << ' ' << width << ' ' << options.GridDivisionsPerQuarter * 4 << ' '
            << plan.TapMs << '\n'
            << "layout " << layoutText << "\n\n";
        if (!drumKeys.empty()) out << "# 手动模式 " << drumKeys << "，请先在游戏内切换到左右八键界面。\n";
        std::span<const ArrangedNote> remaining(plan.Notes);
        for (size_t record = 0; record < report.RecordCount; ++record)
        {
            const auto section = record / options.RecordsPerSection + 1;
            const auto local = record % options.RecordsPerSection;
            if (!local)
                out << "section part" << section << ' '
                    << std::min<size_t>(options.RecordsPerSection, report.RecordCount - record) << '\n';
            size_t n = 0;
            while (n < remaining.size() && remaining[n].Slot < (record + 1) * width)
                ++n;
            WriteRecord(out, section, local + 1, width, remaining.first(n), drumKeys);
            remaining = remaining.subspan(n);
        }
        return Save(path, out.str(), plan.SlotCount, plan.Notes.size());
    }

    ParamWriteResult WriteParam(const fs::path& path, const MidiToParamOptions& options,
                                std::span<const Instrument::KeySlot> slots, MidiToParamReport& report)
    {
        if (options.SlotsPerRecord <= 0 || options.RecordsPerSection <= 0) return ParamWriteResult::ValidationFailed;
        ParamPlan plan;
        plan.Report = report;
        plan.TapMs = options.ActionDurationMs;
        for (size_t i = 0; i < slots.size(); ++i)
            for (size_t k = 0; k < Instrument::SCORE_KEYS.size(); ++k)
                if (slots[i][k]) plan.Notes.push_back({i, Instrument::SCORE_KEYS[k], 0, 0, 0});
        const size_t records =
            std::max<size_t>(1, (slots.size() + options.SlotsPerRecord - 1) / options.SlotsPerRecord);
        plan.SlotCount = records * options.SlotsPerRecord;
        plan.Report.RecordCount = records;
        plan.Report.SectionCount = (records + options.RecordsPerSection - 1) / options.RecordsPerSection;
        plan.Report.WrittenNoteCount = plan.Notes.size();
        const auto result = WriteArrangedParam(path, options, plan);
        if (result == ParamWriteResult::Success) report = plan.Report;
        return result;
    }
}
