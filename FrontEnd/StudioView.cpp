#include "OverlayWindow.h"
#include "Instrument/InstrumentRegistry.h"
#include "PathText.h"

#include "Studio/PianoRoll.h"
#include "Studio/StudioUi.h"

#include <RmlUi/Core/ElementInstancer.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace FrontEnd
{
    namespace
    {
        std::string Pitch(int value)
        {
            constexpr const char* names[]{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
            return names[value % 12] + std::to_string(value / 12 - 1);
        }

    }

    void OverlayWindow::SetupStudio()
    {
        static Rml::ElementInstancerGeneric<PianoRoll> instancer;
        Rml::Factory::RegisterElementInstancer("piano-roll", &instancer);
        Editor.Create(Host, L"WarmNote 制谱工坊", "studio", 880, 748, false, *this);

        const auto instruments = Instrument::All();
        const size_t split = (instruments.size() + 1) / 2;
        std::string rows[2];
        for (size_t i = 0; i < instruments.size(); ++i)
        {
            const auto& profile = instruments[i];
            rows[i < split ? 0 : 1] += std::format("<button id='studio-inst-{}'>{}</button>", profile.Id,
                                                   Rml::StringUtilities::EncodeRml(std::string(profile.Name)));
        }
        Editor.Get("instruments-a").SetInnerRML(rows[0]);
        Editor.Get("instruments-b").SetInnerRML(rows[1]);
        std::string grids;
        for (const auto grid : GridSizes)
            grids += std::format("<button id='fit-grid-{}'>1/{}</button>", grid, 4 * grid);
        Editor.Get("fit-grid-options").SetInnerRML(grids);
        std::string presets;
        if (const auto* drum = Instrument::Find(MI_WINDFEATHER_DRUM))
            for (int bpm : drum->RhythmBpms)
                presets += std::format("<button id='studio-tempo-{}'>{}</button>", bpm, bpm);
        Editor.Get("drum-presets").SetInnerRML(presets);
        UpdatePreview();
    }

    void OverlayWindow::Import(const fs::path& path)
    {
        CloseFit();
        const auto error = Workshop.Import(path);
        if (!error.empty())
            return ShowMessage((Workshop.Source.empty() ? "导入失败 · " : "导入失败，已保留上次预览 · ") + error, true);
        ResetSuggestion();
        if (Workshop.Instrument == MI_WINDFEATHER_DRUM && !Workshop.Settings.DrumEnabled) SetAdvanced(true);
        DisplaySource();
    }

    void OverlayWindow::DisplaySource()
    {
        const auto& path = Workshop.Source;
        Zoom = 1;
        Page = 0;
        Editor.Text("filename", BackEnd::Utf8(path.filename()));
        const auto timing =
            !Workshop.Midi.TrackTempos.empty() ? "独立序列"
            : !Workshop.Midi.TimeDivision.TicksPerQuarterNote
                ? "SMPTE"
                : std::format("{}{} BPM", Workshop.Midi.TempoMap.GetSegments().size() > 1 ? "起始 " : "",
                              Workshop.Bpm());
        Editor.Text("stats",
                    std::format("{} 音轨    ·    {} 音符    ·    {}    ·    {}", Workshop.Midi.TrackNames.size(),
                                Workshop.Midi.Notes.size(), timing, Stamp(Workshop.DurationMs() / 1000.0)));
        Editor.Text("import-state", Workshop.RecoveredTail ? "已兼容导入" : "MIDI");

        std::string items;
        for (size_t i = 0; i < Workshop.Parts.size(); ++i)
        {
            const auto& part = Workshop.Parts[i];
            auto name = Workshop.Midi.TrackNames[part.Track];
            if (name.empty()) name = std::format("音轨 {:02}", part.Track + 1);
            const auto detail = std::format("轨 {:02}   ·   通道 {:02}   ·   {} 音符", part.Track + 1, part.Channel + 1,
                                            part.Notes.size());
            items += std::format("<div class='part-row'><button class='part' id='studio-part-{}'>"
                                 "<span class='tick icon' style='background-color:#{:06x};'>&#xE73E;</span>"
                                 "<span class='part-title truncate'>{}</span>"
                                 "<span class='part-info'>{}</span></button>"
                                 "<button class='role' id='studio-role-{}'></button></div>",
                                 i, Colors[i % Colors.size()], Rml::StringUtilities::EncodeRml(name), detail, i);
        }
        auto& list = Editor.Get("parts");
        list.SetInnerRML(items);
        list.SetScrollTop(0);
        UpdatePreview();
    }

    void OverlayWindow::StudioAction(const std::string& action)
    {
        using Interpreter::PartRole;
        auto& settings = Workshop.Settings;
        const bool drum = Workshop.Instrument == MI_WINDFEATHER_DRUM;
        if (action == "advanced") return SetAdvanced(!AdvancedOpen);
        if (action.starts_with("inst-"))
        {
            const int id = std::stoi(action.substr(5));
            if (!Instrument::Find(id) || id == Workshop.Instrument) return;
            ResetSuggestion();
            Workshop.SelectInstrument(id);
            if (id == MI_WINDFEATHER_DRUM) SetAdvanced(true);
        }
        else if (action.starts_with("layout-"))
        {
            const auto keys = std::stoul(action.substr(7));
            if (keys == settings.LayoutKeys) return;
            ResetSuggestion();
            settings.LayoutKeys = keys;
            if (settings.Polyphony > int(settings.LayoutKeys)) settings.Polyphony = 0;
        }
        else if (action.starts_with("part-") || action.starts_with("role-"))
        {
            const auto index = std::stoul(action.substr(5));
            if (index >= Workshop.Parts.size()) return;
            ResetSuggestion();
            auto& part = Workshop.Parts[index];
            if (drum)
                part.DrumSelected = !part.DrumSelected;
            else if (action.starts_with("part-"))
                part.Selected = !part.Selected;
            else
                part.Role = part.Role == PartRole::Accompaniment ? PartRole::Melody
                            : part.Role == PartRole::Melody      ? PartRole::Bass
                                                                 : PartRole::Accompaniment;
        }
        else if (action == "all" || action == "none")
        {
            ResetSuggestion();
            for (auto& part : Workshop.Parts)
                (drum ? part.DrumSelected : part.Selected) = action == "all";
        }
        else if (action.starts_with("grid-"))
        {
            const auto grid = std::stoi(action.substr(5));
            if (grid != Workshop.Grid) ResetSuggestion();
            Workshop.Grid = grid;
            if (View == RollView::Original) View = RollView::Quantized;
        }
        else if (action.starts_with("view-"))
            View = RollView(std::stoi(action.substr(5)));
        else if (!EditArrangement(action))
        {
            if (action == "zoom-in" && Zoom < 64)
            {
                Zoom *= 2;
                Page *= 2;
            }
            else if (action == "zoom-out" && Zoom > 1)
            {
                Zoom /= 2;
                Page /= 2;
            }
            else if (action == "left" && Page > 0)
                --Page;
            else if (action == "right" && Page + 1 < Zoom)
                ++Page;
            else if (action == "fit")
            {
                Zoom = 1;
                Page = 0;
            }
            return UpdateTimeline();
        }
        UpdatePreview();
    }

    void OverlayWindow::UpdatePreview()
    {
        const bool loaded = !Workshop.Parts.empty();
        const bool drum = Workshop.Instrument == MI_WINDFEATHER_DRUM;
        size_t selected = 0, available = 0;
        for (size_t i = 0; i < Workshop.Parts.size(); ++i)
        {
            const auto& part = Workshop.Parts[i];
            const auto index = std::to_string(i);
            auto& row = Editor.Get("studio-part-" + index);
            const bool usable = !drum || part.Channel == 9;
            Enable(row, usable);
            row.SetClass("muted", !part.Enabled(drum));
            available += usable;
            auto& role = Editor.Get("studio-role-" + index);
            const bool melody = part.Role == Interpreter::PartRole::Melody;
            const bool bass = part.Role == Interpreter::PartRole::Bass;
            role.SetClass("hidden", drum && !usable);
            Editor.Text("studio-role-" + index, drum ? "鼓轨" : melody ? "主旋律" : bass ? "低音" : "伴奏");
            role.SetClass("melody", melody);
            role.SetClass("bass", bass);
            selected += part.Enabled(drum);
        }
        Editor.Text("part-count", std::format("{}/{}", selected, available));
        Enable(Editor.Get("studio-all"), selected < available);
        Enable(Editor.Get("studio-none"), selected > 0);
        for (const auto grid : GridSizes)
        {
            auto& button = Editor.Get("studio-grid-" + std::to_string(grid));
            button.SetClass("selected", Workshop.Grid == grid);
        }

        const auto error = Workshop.Analyze(Arrangement);
        const auto& report = Arrangement.Report;
        if (!error.empty() && View == RollView::Arranged) View = RollView::Quantized;
        for (int i = 0; i < 3; ++i)
        {
            auto& button = Editor.Get("studio-view-" + std::to_string(i));
            Enable(button, loaded && (i != int(RollView::Arranged) || error.empty()));
            button.SetClass("selected", i == int(View));
        }
        auto& roll = static_cast<PianoRoll&>(Editor.Get("roll"));
        if (View == RollView::Arranged)
        {
            roll.Notes.clear();
            roll.Notes.reserve(Arrangement.Notes.size());
            for (const auto& note : Arrangement.Notes)
            {
                const double start = note.Slot * 60.0 / report.OutputBpm;
                const double length = (note.HoldMs ? note.HoldMs : Arrangement.TapMs) / 1000.0;
                roll.Notes.push_back({start, start + length, note.Pitch, note.Part});
            }
            PreviewSeconds = report.DurationMilliseconds / 1000.0;
        }
        else
        {
            roll.Notes = Workshop.Preview(View == RollView::Original);
            PreviewSeconds = drum && Workshop.Settings.DrumBpm && View == RollView::Quantized && error.empty()
                                 ? report.DurationMilliseconds / 1000.0
                                 : Workshop.Midi.DurationMicroseconds / 1e6;
        }
        roll.Low = 48;
        roll.High = 84;
        if (!roll.Notes.empty())
        {
            int low = 127, high = 0;
            for (const auto& note : roll.Notes)
            {
                low = std::min(low, note.Pitch);
                high = std::max(high, note.Pitch);
                PreviewSeconds = std::max(PreviewSeconds, std::max(note.End, note.Start + .001));
            }
            roll.Low = std::max(0, std::min(low - 2, (low + high) / 2 - 12));
            roll.High = std::min(127, std::max(high + 2, roll.Low + 24));
            roll.Low = std::min(roll.Low, roll.High - 24);
        }
        Editor.Text("note-count", std::format("{} 音符", roll.Notes.size()));
        Editor.Text("empty-roll", !loaded      ? "导入音乐后预览全曲"
                                  : selected   ? ""
                                  : !available ? "该曲没有可用的鼓轨"
                                               : "在左侧勾选要预览的声部");
        UpdateTimeline();
        UpdateInstrument(error);
    }

    void OverlayWindow::UpdateTimeline()
    {
        const bool loaded = !Workshop.Parts.empty();
        auto& roll = static_cast<PianoRoll&>(Editor.Get("roll"));
        roll.Span = std::max(PreviewSeconds, .001) / Zoom;
        roll.Begin = Page * roll.Span;
        roll.Dirty = true;
        Editor.Dirty = true;
        Editor.Text("studio-fit", Zoom == 1 ? "全曲" : std::format("{}×", Zoom));
        Enable(Editor.Get("studio-fit"), Zoom > 1);
        Enable(Editor.Get("studio-zoom-out"), Zoom > 1);
        Enable(Editor.Get("studio-zoom-in"), loaded && Zoom < 64 && roll.Span > .2);
        Enable(Editor.Get("studio-left"), Page > 0);
        Enable(Editor.Get("studio-right"), Page + 1 < Zoom);
        for (int i = 0; i <= 4; ++i)
            Editor.Text("time-" + std::to_string(i),
                        loaded ? Stamp(roll.Begin + roll.Span * i / 4, roll.Span < 4) : "");
    }

    void OverlayWindow::UpdateInstrument(const std::string& error)
    {
        const auto& settings = Workshop.Settings;
        const auto& profile = *Instrument::Find(Workshop.Instrument);
        const auto* layout = settings.LayoutKeys ? profile.FindLayout(settings.LayoutKeys) : profile.DefaultLayout();
        for (const auto& item : Instrument::All())
            Editor.Get("studio-inst-" + std::to_string(item.Id)).SetClass("selected", item.Id == profile.Id);
        for (const auto count : {14, 21})
        {
            auto& choice = Editor.Get("studio-layout-" + std::to_string(count));
            const auto* candidate = profile.FindLayout(count);
            choice.SetClass("hidden", !candidate);
            choice.SetClass("selected", candidate && layout == candidate);
        }

        std::string info;
        if (layout)
        {
            const auto range = *layout->NominalRange();
            info = std::format("{} – {}", Pitch(range.Min), Pitch(range.Max));
            const auto& notes = static_cast<PianoRoll&>(Editor.Get("roll")).Notes;
            const auto outside = std::ranges::count_if(notes, [&](const auto& note)
                                                       { return note.Pitch < range.Min || note.Pitch > range.Max; });
            if (outside) info += std::format("   ·   {} 音超出音域", outside);
        }
        else if (profile.HasAction("SwitchMode"))
            info = "第 10 通道 · 手动模式 · 双手八键";
        else
            info = "PC 键位待核实";
        Editor.Text("range", info);

        const auto& report = Arrangement.Report;
        const bool drum = profile.Id == MI_WINDFEATHER_DRUM;
        UpdateArrangementControls(error);
        Enable(Editor.Get("export"), error.empty());
        if (Workshop.Source.empty())
            ShowMessage("点击「导入 MIDI」或直接拖入 .mid、.midi 文件");
        else if (!error.empty())
            ShowMessage(error, true);
        else if (drum)
            ShowMessage(std::format("鼓谱 {}  ·  跳过或合并 {} 音  ·  使用手动模式，速度由琴谱控制",
                                    Stamp(report.DurationMilliseconds / 1000.0), report.DroppedNoteCount));
        else if (report.MelodyCount)
            ShowMessage(std::format("成谱 {}  ·  主旋律保留 {} / {} 音  ·  {}",
                                    Stamp(report.DurationMilliseconds / 1000.0), report.WrittenMelodyCount,
                                    report.MelodyCount,
                                    report.WrittenMelodyCount == report.MelodyCount ? "点击声部角色可调整优先级"
                                    : Workshop.Grid < 8                             ? "可尝试 1/32 量化或调整复音"
                                                                                    : "请检查复音、半音和越界设置"));
        else
            ShowMessage(std::format("成谱 {}    ·    舍弃 {} 音    ·    点击声部的角色可切换主旋律、低音或伴奏",
                                    Stamp(report.DurationMilliseconds / 1000.0), report.DroppedNoteCount));
        Editor.Dirty = true;
    }
}
