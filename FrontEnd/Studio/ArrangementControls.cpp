#include "../OverlayWindow.h"
#include "Instrument/InstrumentRegistry.h"
#include "StudioUi.h"
#include <algorithm>

namespace FrontEnd
{
    void OverlayWindow::SetAdvanced(bool visible)
    {
        AdvancedOpen = visible;
        Editor.Document->SetClass("advanced", visible);
        Editor.Get("studio-advanced").SetClass("selected", visible);
        Editor.Text("advanced-arrow", visible ? "\uE70E" : "\uE70D");
        Editor.Dirty = true;
    }

    void OverlayWindow::ResetSuggestion()
    {
        if (!BeforeSuggestion) return;
        Workshop.Settings = std::move(*BeforeSuggestion);
        BeforeSuggestion.reset();
    }

    bool OverlayWindow::EditArrangement(const std::string& action)
    {
        auto& settings = Workshop.Settings;
        const auto& profile = *Instrument::Find(Workshop.Instrument);
        const bool drum = profile.Id == MI_WINDFEATHER_DRUM;
        if (action == "reset")
        {
            const auto keys = settings.LayoutKeys;
            settings = {};
            settings.LayoutKeys = keys;
            ManualArrangement = false;
            BeforeSuggestion.reset();
            return true;
        }
        if (drum && action == "pads")
            settings.DrumEnabled = !settings.DrumEnabled;
        else if (drum && action == "pads-limit")
            settings.Polyphony = (settings.Polyphony ? settings.Polyphony : 2) % 4 + 1;
        else if (drum && action.starts_with("tempo-"))
            settings.DrumBpm = std::stoi(action.substr(6));
        else if (drum && action.starts_with("bpm"))
        {
            const int current = settings.DrumBpm ? settings.DrumBpm : Workshop.Bpm();
            settings.DrumBpm = action == "bpm" ? 0 : std::clamp(current + (action == "bpm-more" ? 1 : -1), 30, 300);
        }
        else if (action.starts_with("shift") || action.starts_with("octave"))
        {
            const bool shift = action.starts_with("shift");
            auto& value = shift ? settings.Transpose : settings.Octave;
            const int bound = shift ? 12 : 4;
            if (action.ends_with("-less") || action.ends_with("-more"))
                value = std::clamp(value.value_or(shift ? Arrangement.Report.Transpose : 0) +
                                       (action.ends_with("-more") ? 1 : -1),
                                   -bound, bound);
            else if (value)
                value.reset();
            else
                value = 0;
        }
        else if (action.starts_with("limit"))
        {
            const auto* layout =
                settings.LayoutKeys ? profile.FindLayout(settings.LayoutKeys) : profile.DefaultLayout();
            if (!layout) return false;
            const int current = settings.Polyphony ? settings.Polyphony : profile.SuggestedPolyphony.value_or(1);
            settings.Polyphony = action == "limit" ? 0
                                                   : std::clamp(current + (action.ends_with("-more") ? 1 : -1), 1,
                                                                int(layout->RowC.size() * 7));
            if (settings.Polyphony > 1) settings.FluteTremolo = false;
        }
        else if (action == "semitone")
            settings.Accidentals = Interpreter::Semitone((size_t(settings.Accidentals) + 1) % Semitones.size());
        else if (action == "fold")
            settings.FoldOctaves = !settings.FoldOctaves;
        else if (action == "hold")
        {
            if (profile.HasAction("Tremolo") && settings.Sustain && settings.Polyphony <= 1 && !settings.FluteTremolo)
                settings.FluteTremolo = true;
            else
            {
                settings.FluteTremolo = false;
                settings.Sustain = !settings.Sustain;
            }
        }
        else
            return false;

        // 手动编辑以当前试听方案为起点，此后仅按用户设置进行评估。
        if (!drum)
        {
            BeforeSuggestion.reset();
            ManualArrangement = true;
        }
        return true;
    }

    void OverlayWindow::UpdateArrangementControls(const std::string& error)
    {
        const auto& settings = Workshop.Settings;
        const auto& profile = *Instrument::Find(Workshop.Instrument);
        const auto* layout = settings.LayoutKeys ? profile.FindLayout(settings.LayoutKeys) : profile.DefaultLayout();
        const auto& report = Arrangement.Report;
        Editor.Get("studio-advanced").SetClass("manual", ManualArrangement);
        Editor.Text("advanced-label", ManualArrangement ? "高级设置 · 手动" : "高级设置");
        Editor.Text("arrange-title", profile.Id == MI_WINDFEATHER_DRUM ? "鼓谱设置"
                                     : ManualArrangement               ? "手动编曲"
                                                                       : "自动编曲");
        const auto number = [](std::optional<int> value)
        { return value ? std::format("{:+}", *value) : std::string("自动"); };
        Editor.Text("studio-shift", number(settings.Transpose));
        Editor.Text("studio-octave", number(settings.Octave));
        Editor.Text("studio-limit", settings.Polyphony ? std::to_string(settings.Polyphony)
                                    : layout           ? std::format("默认 {}", profile.SuggestedPolyphony.value_or(1))
                                                       : "—");
        Editor.Text("studio-semitone", Semitones[size_t(settings.Accidentals)]);
        Editor.Text("studio-fold", settings.FoldOctaves ? "折回" : "舍弃");
        const bool hold = profile.HasAction("Hold");
        Editor.Text("studio-hold", settings.FluteTremolo ? "颤音" : hold && settings.Sustain ? "自动" : "短按");
        Enable(Editor.Get("studio-hold"), hold);
        const auto stepper = [&](const std::string& key, int current, int minimum, int maximum)
        {
            Enable(Editor.Get("studio-" + key), layout != nullptr);
            Enable(Editor.Get("studio-" + key + "-less"), layout && current > minimum);
            Enable(Editor.Get("studio-" + key + "-more"), layout && current < maximum);
        };
        stepper("shift", settings.Transpose.value_or(report.Transpose), -12, 12);
        stepper("octave", settings.Octave.value_or(0), -4, 4);
        stepper("limit", settings.Polyphony ? settings.Polyphony : profile.SuggestedPolyphony.value_or(1), 1,
                layout ? int(layout->RowC.size() * 7) : 0);
        Enable(Editor.Get("studio-semitone"), layout != nullptr);
        Enable(Editor.Get("studio-fold"), layout != nullptr);
        const bool drum = profile.Id == MI_WINDFEATHER_DRUM;
        Editor.Get("controls").SetClass("hidden", drum);
        Editor.Get("drum-controls").SetClass("hidden", !drum);
        if (drum)
        {
            Editor.Text("studio-pads", settings.DrumEnabled ? "手动八键已启用" : "启用手动八键");
            Editor.Get("studio-pads").SetClass("selected", settings.DrumEnabled);
            Editor.Text("studio-pads-limit", std::format("{} 键", settings.Polyphony ? settings.Polyphony : 2));
            Editor.Get("studio-tempo-0").SetClass("selected", !settings.DrumBpm);
            for (int bpm : profile.RhythmBpms)
                Editor.Get("studio-tempo-" + std::to_string(bpm)).SetClass("selected", settings.DrumBpm == bpm);
            Editor.Text("studio-bpm", std::format("{} BPM", settings.DrumBpm ? settings.DrumBpm : Workshop.Bpm()));
        }
        Editor.Text(
            "analysis",
            error.empty()
                ? std::format("移调 {:+}    ·    八度调整 {}    ·    半音修正 {}    ·    合并或简化 {}    ·    长按 {}",
                              report.Transpose, report.OctaveChanges, report.SemitoneChanges, report.ReducedNotes,
                              report.HeldNotes)
                : "点击移调或八度的数值可切换自动模式");
        Editor.Text("export-info",
                    error.empty() ? std::format("保留 {} / {} 音符", report.WrittenNoteCount, report.SelectedNoteCount)
                                  : "");
        if (drum)
            Editor.Text("analysis", "Tab 切到手动八键 ASDF / HJKL，速度只影响琴谱。四键模式会触发循环。");
        else if (report.FinalTranspose && error.empty())
            Editor.Text("analysis",
                        std::format("竖琴分段移调  {:+}   ·   {} 起 {:+}   ·   半音修正 {}   ·   合并或简化 {}",
                                    report.Transpose, Stamp(report.ChangeMs / 1000.), *report.FinalTranspose,
                                    report.SemitoneChanges, report.ReducedNotes));
        else if ((profile.Id == MI_HARMONICA || profile.Id == MI_FLUTE) && settings.Polyphony > 1)
            Editor.Text("analysis", "实机测试中和弦只持续一个音。建议将复音设为 1，保留主旋律。");
        else if (settings.FluteTremolo && error.empty())
            Editor.Text("analysis", std::format("移调 {:+}  ·  长按 {}  ·  颤音 {}  ·  仅处理单音长音",
                                                report.Transpose, report.HeldNotes, report.TremoloNotes));
    }
}
