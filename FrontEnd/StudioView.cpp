#include "OverlayWindow.h"
#include "Instrument/InstrumentRegistry.h"
#include "PathText.h"

#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/MeshUtilities.h>
#include <RmlUi/Core/RenderManager.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace FrontEnd
{
    namespace
    {
        constexpr std::array Colors{0x7664cf, 0xd86697, 0x309aa6, 0x5786d3, 0xc7833c, 0x995ab2};
        constexpr std::array GridSizes{1, 2, 4, 8, 16};
        constexpr std::array Semitones{"智能", "向下", "向上", "舍弃", "严格"};

        std::string Stamp(double seconds, bool fine = false)
        {
            const auto ms = std::llround(seconds * 1000);
            auto stamp = std::format("{:02}:{:02}", ms / 60000, ms / 1000 % 60);
            if (fine)
                stamp += std::format(".{:03}", ms % 1000);
            return stamp;
        }

        std::string Pitch(int value)
        {
            constexpr const char* names[]{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
            return names[value % 12] + std::to_string(value / 12 - 1);
        }

        void Enable(Rml::Element& element, bool enabled)
        {
            element.SetClass("unavailable", !enabled);
            if (enabled)
                element.RemoveAttribute("disabled");
            else
                element.SetAttribute("disabled", "disabled");
        }

        // 所有音符共用一个网格，避免为大型 MIDI 的每个音符创建一个界面元素。
        class PianoRoll final : public Rml::Element
        {
        public:
            using Rml::Element::Element;

            std::vector<BackEnd::PreviewNote> Notes;
            double Begin = 0, Span = 1;
            int Low = 48, High = 84;
            bool Dirty = true;

        private:
            Rml::Geometry geometry;
            Rml::Vector2f lastSize{};

            void OnRender() override
            {
                const auto size = GetBox().GetSize(Rml::BoxArea::Content);
                if (size.x < 1 || size.y < 1)
                    return;
                if (Dirty || size != lastSize)
                {
                    Build(size);
                    lastSize = size;
                    Dirty = false;
                }
                geometry.Render(GetAbsoluteOffset().Round());
            }

            void Build(Rml::Vector2f size)
            {
                Rml::Mesh mesh;
                const auto rect = [&](float x, float y, float w, float h, int rgb) {
                    Rml::MeshUtilities::GenerateQuad(mesh, {x, y}, {w, h},
                        Rml::ColourbPremultiplied(Rml::byte(rgb >> 16), Rml::byte(rgb >> 8), Rml::byte(rgb), 255));
                };
                const float dp = GetContext()->GetDensityIndependentPixelRatio();
                const float keyboard = std::round(22 * dp);
                const float width = std::max(1.f, size.x - keyboard);
                const float row = size.y / (High - Low + 1);
                rect(0, 0, size.x, size.y, 0xfaf9ff);
                rect(0, 0, keyboard, size.y, 0xffffff);
                for (int pitch = Low; pitch <= High; ++pitch)
                {
                    const float y = std::round((High - pitch) * row);
                    const float height = std::round((High - pitch + 1) * row) - y;
                    const int step = pitch % 12;
                    if (step == 1 || step == 3 || step == 6 || step == 8 || step == 10)
                    {
                        rect(0, y, keyboard * .62f, height, 0x8984aa);
                        rect(keyboard, y, width, height, 0xf1effb);
                    }
                    if (step == 0)
                        rect(0, y + height - 1, size.x, 1, 0xdcd8f1);
                }
                for (int i = 0; i < 16; ++i)
                    rect(keyboard + std::round(width * i / 16), 0, 1, size.y, i % 4 ? 0xeceaf7 : 0xd9d5ee);

                for (const auto& note : Notes)
                {
                    if (note.Start >= Begin + Span || note.End < Begin ||
                        (note.End == Begin && note.Start < Begin))
                        continue;
                    const float x = std::clamp(float((note.Start - Begin) / Span) * width, 0.f, width - 1);
                    const float end = std::min(width, std::max(x + 2 * dp, float((note.End - Begin) / Span) * width));
                    const float h = std::max(1.f, row * .85f);
                    const float y = (High - note.Pitch + .5f) * row - h * .5f;
                    rect(keyboard + x, y, end - x, h, Colors[note.Part % Colors.size()]);
                }
                geometry = GetRenderManager()->MakeGeometry(std::move(mesh));
            }
        };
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
            rows[i < split ? 0 : 1] += std::format(
                "<button id='studio-inst-{}'>{}</button>", profile.Id,
                Rml::StringUtilities::EncodeRml(std::string(profile.Name)));
        }
        Editor.Get("instruments-a").SetInnerRML(rows[0]);
        Editor.Get("instruments-b").SetInnerRML(rows[1]);
        std::string presets;
        if (const auto* drum = Instrument::Find(MI_WINDFEATHER_DRUM))
            for (int bpm : drum->RhythmBpms)
                presets += std::format("<button id='studio-tempo-{}'>{}</button>", bpm, bpm);
        Editor.Get("drum-presets").SetInnerRML(presets);
        UpdatePreview();
    }

    void OverlayWindow::Import(const fs::path& path)
    {
        if (AudioJob.valid()) return ShowMessage("请先完成或取消当前分析");
        const auto ext = path.extension().wstring();
        if (!_wcsicmp(ext.c_str(), L".wav") || !_wcsicmp(ext.c_str(), L".mp3"))
        {
            CancelAudio = std::stop_source{};
            try
            {
                AudioJob = std::async(std::launch::async, [path, stop = CancelAudio.get_token()] {
                    AudioResult result;
                    result.Error = result.Input.Import(path, stop);
                    return result;
                });
            }
            catch (const std::exception&)
            {
                return ShowMessage("无法启动音频分析，请稍后再试", true);
            }
            Enable(Editor.Get("export"), false);
            Editor.Text("import-label", "取消分析");
            Editor.Text("import-state", "分析中");
            Editor.Text("hint", "音频在本机分析，原文件保持不变");
            ShowMessage("正在识别声部和节拍 · " + BackEnd::Utf8(path.filename()));
            Editor.Dirty = true;
            return;
        }
        if (_wcsicmp(ext.c_str(), L".mid") && _wcsicmp(ext.c_str(), L".midi"))
            return ShowMessage("请导入 MIDI、WAV 或 MP3 文件", true);
        const auto error = Workshop.Import(path);
        if (!error.empty())
            return ShowMessage((Workshop.Source.empty() ? "导入失败 · " : "导入失败，已保留上次预览 · ") + error, true);

        DisplaySource();
    }

    void OverlayWindow::FinishAudioImport()
    {
        AudioResult result;
        try { result = AudioJob.get(); }
        catch (const std::exception&) { result.Error = "音频分析失败，请检查文件或可用内存"; }
        Editor.Text("import-label", "导入音乐");
        Editor.Text("hint", "支持拖入 MIDI / WAV / MP3");
        const bool cancelled = CancelAudio.stop_requested();
        if (cancelled || !result.Error.empty())
        {
            Editor.Text("import-state", Workshop.Source.empty() ? "等待导入" :
                Workshop.AudioSource ? "音频估算" : Workshop.RecoveredTail ? "已兼容导入" : "已导入");
            UpdatePreview();
            ShowMessage(cancelled ? "已取消分析" : result.Error, !cancelled);
            return;
        }
        // 用户在分析期间对乐器、量化和编曲参数的修改仍然有效。
        result.Input.Instrument = Workshop.Instrument;
        result.Input.Grid = Workshop.Grid;
        result.Input.Settings = Workshop.Settings;
        Workshop = std::move(result.Input);
        DisplaySource();
    }

    void OverlayWindow::DisplaySource()
    {
        const auto& path = Workshop.Source;
        Zoom = 1;
        Page = 0;
        Editor.Text("filename", BackEnd::Utf8(path.filename()));
        if (Workshop.AudioSource)
        {
            const auto tempo = Workshop.Midi.TempoMap.GetSegments().front().MicrosecondsPerQuarterNote;
            Editor.Text("stats", std::format("{} 声部    ·    {} 音符    ·    约 {:.1f} BPM    ·    {}",
                Workshop.Parts.size(), Workshop.Midi.Notes.size(), 60000000./tempo, Stamp(Workshop.DurationMs()/1000.)));
        }
        else
        {
            const auto timing = !Workshop.Midi.TrackTempos.empty() ? "独立序列" :
                !Workshop.Midi.TimeDivision.TicksPerQuarterNote ? "SMPTE" :
                std::format("{}{} BPM", Workshop.Midi.TempoMap.GetSegments().size() > 1 ? "起始 " : "", Workshop.Bpm());
            Editor.Text("stats", std::format("{} 音轨    ·    {} 音符    ·    {}    ·    {}",
                Workshop.Midi.TrackNames.size(), Workshop.Midi.Notes.size(), timing,
                Stamp(Workshop.DurationMs() / 1000.0)));
        }
        Editor.Text("import-state", Workshop.AudioSource ? "音频估算" : Workshop.RecoveredTail ? "已兼容导入" : "已导入");

        std::string items;
        for (size_t i = 0; i < Workshop.Parts.size(); ++i)
        {
            const auto& part = Workshop.Parts[i];
            auto name = Workshop.Midi.TrackNames[part.Track];
            if (name.empty())
                name = std::format("音轨 {:02}", part.Track + 1);
            const auto detail = Workshop.AudioSource ? std::format("自动识别   ·   {} 音符", part.Notes.size()) :
                std::format("轨 {:02}   ·   通道 {:02}   ·   {} 音符", part.Track + 1, part.Channel + 1, part.Notes.size());
            items += std::format(
                "<div class='part-row'><button class='part' id='studio-part-{}'>"
                "<span class='tick icon' style='background-color:#{:06x};'>&#xE73E;</span>"
                "<span class='part-title truncate'>{}</span>"
                "<span class='part-info'>{}</span></button>"
                "<button class='role' id='studio-role-{}'></button></div>",
                i, Colors[i % Colors.size()], Rml::StringUtilities::EncodeRml(name),
                detail, i);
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
        const auto& profile = *Instrument::Find(Workshop.Instrument);
        const bool drum = Workshop.Instrument == MI_WINDFEATHER_DRUM;
        if (action.starts_with("inst-"))
        {
            const int id = std::stoi(action.substr(5));
            if (!Instrument::Find(id) || id == Workshop.Instrument) return;
            Workshop.Instrument = id;
            settings.LayoutKeys = 0;
            settings.Polyphony = 0;
            settings.DrumEnabled = false;
            settings.FluteTremolo = false;
        }
        else if (action.starts_with("layout-"))
        {
            settings.LayoutKeys = std::stoul(action.substr(7));
            if (settings.Polyphony > int(settings.LayoutKeys)) settings.Polyphony = 0;
        }
        else if (action.starts_with("part-") || action.starts_with("role-"))
        {
            const auto index = std::stoul(action.substr(5));
            if (index >= Workshop.Parts.size()) return;
            auto& part = Workshop.Parts[index];
            if (drum)
                part.DrumSelected = !part.DrumSelected;
            else if (action.starts_with("part-"))
                part.Selected = !part.Selected;
            else
                part.Role = part.Role == PartRole::Accompaniment ? PartRole::Melody :
                            part.Role == PartRole::Melody ? PartRole::Bass : PartRole::Accompaniment;
        }
        else if (action == "all" || action == "none")
        {
            for (auto& part : Workshop.Parts)
                (drum ? part.DrumSelected : part.Selected) = action == "all";
        }
        else if (drum && action == "pads")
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
        else if (action.starts_with("grid-"))
        {
            Workshop.Grid = std::stoi(action.substr(5));
            if (View == RollView::Original) View = RollView::Quantized;
        }
        else if (action.starts_with("view-"))
            View = RollView(std::stoi(action.substr(5)));
        else if (action.starts_with("shift") || action.starts_with("octave"))
        {
            const bool shift = action.starts_with("shift");
            auto& value = shift ? settings.Transpose : settings.Octave;
            const int bound = shift ? 12 : 4;
            if (action.ends_with("-less") || action.ends_with("-more"))
                value = std::clamp(value.value_or(shift ? Arrangement.Report.Transpose : 0) +
                                   (action.ends_with("-more") ? 1 : -1), -bound, bound);
            else if (value) value.reset();
            else value = 0;
        }
        else if (action.starts_with("limit"))
        {
            const auto* layout = settings.LayoutKeys ? profile.FindLayout(settings.LayoutKeys) : profile.DefaultLayout();
            if (!layout) return;
            const int current = settings.Polyphony ? settings.Polyphony : profile.SuggestedPolyphony.value_or(1);
            settings.Polyphony = action == "limit" ? 0 :
                std::clamp(current + (action.ends_with("-more") ? 1 : -1), 1, int(layout->RowC.size() * 7));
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
        else if (action == "reset")
        {
            const auto keys = settings.LayoutKeys;
            settings = {};
            settings.LayoutKeys = keys;
            Workshop.Grid = settings.GridDivisionsPerQuarter;
        }
        else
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
            else if (action == "left" && Page > 0) --Page;
            else if (action == "right" && Page + 1 < Zoom) ++Page;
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
            PreviewSeconds = drum && Workshop.Settings.DrumBpm && View == RollView::Quantized && error.empty() ?
                report.DurationMilliseconds / 1000.0 : Workshop.Midi.DurationMicroseconds / 1e6;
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
        Editor.Text("empty-roll", !loaded ? "导入音乐后预览全曲" : selected ? "" :
                    !available ? "该曲没有可用的鼓轨" : "在左侧勾选要预览的声部");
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
            Editor.Text("time-" + std::to_string(i), loaded ? Stamp(roll.Begin + roll.Span * i / 4, roll.Span < 4) : "");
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
            const auto outside = std::ranges::count_if(notes, [&](const auto& note) {
                return note.Pitch < range.Min || note.Pitch > range.Max;
            });
            if (outside)
                info += std::format("   ·   {} 音超出音域", outside);
        }
        else if (profile.HasAction("SwitchMode"))
            info = "第 10 通道 · 手动模式 · 双手八键";
        else
            info = "PC 键位待核实";
        Editor.Text("range", info);

        const auto& report = Arrangement.Report;
        const auto number = [](std::optional<int> value) {
            return value ? std::format("{:+}", *value) : std::string("自动");
        };
        Editor.Text("studio-shift", number(settings.Transpose));
        Editor.Text("studio-octave", number(settings.Octave));
        Editor.Text("studio-limit", settings.Polyphony ? std::to_string(settings.Polyphony) :
            layout ? std::format("默认 {}", profile.SuggestedPolyphony.value_or(1)) : "—");
        Editor.Text("studio-semitone", Semitones[size_t(settings.Accidentals)]);
        Editor.Text("studio-fold", settings.FoldOctaves ? "折回" : "舍弃");
        const bool hold = profile.HasAction("Hold");
        Editor.Text("studio-hold", settings.FluteTremolo ? "颤音" : hold && settings.Sustain ? "自动" : "短按");
        Enable(Editor.Get("studio-hold"), hold);
        const auto stepper = [&](const std::string& key, int current, int minimum, int maximum) {
            Enable(Editor.Get("studio-" + key), layout != nullptr);
            Enable(Editor.Get("studio-" + key + "-less"), layout && current > minimum);
            Enable(Editor.Get("studio-" + key + "-more"), layout && current < maximum);
        };
        stepper("shift", settings.Transpose.value_or(report.Transpose), -12, 12);
        stepper("octave", settings.Octave.value_or(0), -4, 4);
        stepper("limit", settings.Polyphony ? settings.Polyphony : profile.SuggestedPolyphony.value_or(1),
                1, layout ? int(layout->RowC.size() * 7) : 0);
        Enable(Editor.Get("studio-semitone"), layout != nullptr);
        Enable(Editor.Get("studio-fold"), layout != nullptr);
        Enable(Editor.Get("export"), error.empty() && !AudioJob.valid());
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
        Editor.Text("analysis", error.empty() ?
            std::format("移调 {:+}    ·    八度调整 {}    ·    半音修正 {}    ·    合并或简化 {}    ·    长按 {}",
                report.Transpose, report.OctaveChanges, report.SemitoneChanges, report.ReducedNotes, report.HeldNotes) :
            "点击移调或八度的数值可切换自动模式");
        Editor.Text("export-info", error.empty() ? std::format("保留 {} / {} 音符", report.WrittenNoteCount,
                    report.SelectedNoteCount) : "");
        if (drum)
            Editor.Text("analysis", "Tab 切到手动八键 ASDF / HJKL，速度只影响琴谱。四键模式会触发循环。");
        else if (report.FinalTranspose && error.empty())
            Editor.Text("analysis", std::format("竖琴分段移调  {:+}   ·   {} 起 {:+}   ·   半音修正 {}   ·   合并或简化 {}",
                report.Transpose, Stamp(report.ChangeMs/1000.), *report.FinalTranspose, report.SemitoneChanges, report.ReducedNotes));
        else if ((profile.Id == MI_HARMONICA || profile.Id == MI_FLUTE) && settings.Polyphony > 1)
            Editor.Text("analysis", "实机测试中和弦只持续一个音。建议将复音设为 1，保留主旋律。");
        else if (settings.FluteTremolo && error.empty())
            Editor.Text("analysis", std::format("移调 {:+}  ·  长按 {}  ·  颤音 {}  ·  仅处理单音长音", report.Transpose,
                        report.HeldNotes, report.TremoloNotes));
        if (AudioJob.valid())
            ShowMessage("正在本机分析音频，完成后会更新预览");
        else if (Workshop.Source.empty())
            ShowMessage("选择文件或将 MIDI、WAV、MP3 拖入工坊");
        else if (!error.empty())
            ShowMessage(error, true);
        else if (drum)
            ShowMessage(std::format("鼓谱 {}  ·  跳过或合并 {} 音  ·  使用手动模式，速度由琴谱控制", Stamp(report.DurationMilliseconds / 1000.0), report.DroppedNoteCount));
        else if (Workshop.AudioSource)
            ShowMessage(std::format("成谱 {}  ·  旋律来自音频估算，纯伴奏不会自动补上人声旋律", Stamp(report.DurationMilliseconds / 1000.0)));
        else if (report.MelodyCount)
            ShowMessage(std::format("成谱 {}  ·  主旋律保留 {} / {} 音  ·  {}", Stamp(report.DurationMilliseconds / 1000.0),
                report.WrittenMelodyCount, report.MelodyCount,
                report.WrittenMelodyCount == report.MelodyCount ? "点击声部角色可调整优先级" :
                Workshop.Grid < 8 ? "可尝试 1/32 量化或调整复音" : "请检查复音、半音和越界设置"));
        else
            ShowMessage(std::format("成谱 {}    ·    舍弃 {} 音    ·    点击声部的角色可切换主旋律、低音或伴奏",
                Stamp(report.DurationMilliseconds / 1000.0), report.DroppedNoteCount));
        Editor.Dirty = true;
    }
}
