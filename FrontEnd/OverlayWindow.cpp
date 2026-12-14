#include "OverlayWindow.h"
#include "Instrument/InstrumentRegistry.h"
#include "PathText.h"
#include "ScoreFormat.h"

#include <commdlg.h>
#include <algorithm>
#include <cstdio>
#include <format>

namespace FrontEnd
{
    namespace
    {
        constexpr auto Example = L"旋转不停的八音盒-指弹";
        constexpr int PlayerWidth = 320;
        constexpr int PlayerHeight = 594;
        constexpr int CompactHeight = 76;
        constexpr int QueueHeight = 252;

        std::string TimeText(int milliseconds)
        {
            char buffer[24];
            std::snprintf(buffer, sizeof(buffer), "%02d:%02d", milliseconds / 60000, milliseconds / 1000 % 60);
            return buffer;
        }

        std::string Escape(const std::string& text)
        {
            return Rml::StringUtilities::EncodeRml(text);
        }

        bool IsExtension(const fs::path& path, const wchar_t* extension)
        {
            return _wcsicmp(path.extension().c_str(), extension) == 0;
        }

        fs::path FindSourceMidi(const fs::path& folder, const BackEnd::Track& track)
        {
            const auto find = [&](const std::wstring& stem) -> fs::path {
                if (stem.empty()) return {};
                for (const auto* extension : {L".mid", L".midi"})
                {
                    std::error_code error;
                    auto path = folder / (stem + extension);
                    if (fs::is_regular_file(path, error)) return path;
                }
                return {};
            };
            const auto stem = track.Path.stem().wstring();
            if (auto exact = find(stem); !exact.empty()) return exact;
            // 工坊默认在原名后追加当前乐器，歌名和歌手之间也可能含有分隔符。
            const auto suffix = L" - " + fs::u8path(track.Instrument).wstring();
            return stem.ends_with(suffix) ? find(stem.substr(0, stem.size() - suffix.size())) : fs::path{};
        }
    }

    int OverlayWindow::Run(HINSTANCE instance)
    {
        Host.Init(instance);
        Mini.Create(Host, L"WarmNote 迷你播放器", "player", PlayerWidth, PlayerHeight, true, *this);
        Mini.OnClose = [this] { Exit = true; };
        Mini.OnSeek = [this](int x, bool finished) { Seek(x, finished); };
        SetPinned(true);
        FindScores();
        if (!Files.empty())
            Choose(0);
        else
            RefreshPlayer();
        Mini.Show();

        ULONGLONG nextProgressUpdate = 0;
        while (!Exit)
        {
            MSG message{};
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
            {
                if (message.message == WM_QUIT)
                    return 0;
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            // 对话框、切换文档等操作放在 RmlUi 事件分发之后。
            while (!Exit && !Actions.empty())
            {
                auto action = std::move(Actions.front());
                Actions.pop_front();
                Dispatch(action);
            }
            if (Exit)
                break;
            if (AudioJob.valid() && AudioJob.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
                FinishAudioImport();
            if (auto result = Performance.Tick())
            {
                RefreshPlayer();
                if (*result == Core::PlaybackResult::Completed)
                    Step(BackEnd::TrackChange::Finished);
                else if (*result == Core::PlaybackResult::FocusLost)
                    Notify("游戏已离开前台，演奏已暂停");
                else
                    Notify("演奏失败，请检查谱面和游戏窗口");
            }

            const auto now = GetTickCount64();
            if (HideNoticeAt && now >= HideNoticeAt)
            {
                Mini.Get("notice").SetClass("hidden", true);
                Mini.Dirty = true;
                HideNoticeAt = 0;
            }
            DWORD wait = INFINITE;
            if (HideNoticeAt)
                wait = DWORD(HideNoticeAt - now);
            if (Performance.Playing())
            {
                wait = std::min(wait, 20UL);
                // 只限制进度和唱片的更新频率，曲目列表按显示器节奏刷新。
                if (!IsIconic(Mini.Handle))
                {
                    if (now >= nextProgressUpdate)
                    {
                        RefreshTime();
                        nextProgressUpdate = now + 30;
                    }
                    wait = std::min(wait, DWORD(nextProgressUpdate - now));
                }
            }
            if (AudioJob.valid()) wait = std::min(wait, 50UL);
            Panel::WaitAndDraw(Mini, Editor, wait);
        }
        Performance.Pause();
        return 0;
    }

    void OverlayWindow::SetPinned(bool enable)
    {
        const bool success = Mini.Pin(enable);
        Pinned = (GetWindowLongPtrW(Mini.Handle, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        Mini.Get("pin").SetClass("unpinned", !Pinned);
        Mini.Dirty = true;
        if (!success)
            Notify("无法更改置顶状态");
    }

    void OverlayWindow::ProcessEvent(Rml::Event& event)
    {
        auto* element = event.GetTargetElement();
        while (element && element->GetTagName() != "button")
            element = element->GetParentNode();
        if (element && !element->HasAttribute("disabled"))
            Actions.push_back(element->GetId());
    }

    void OverlayWindow::Dispatch(const std::string& action)
    {
        if (action == "exit")
            Exit = true;
        else if (action == "minimize")
            ShowWindow(Mini.Handle, SW_SHOWMINNOACTIVE);
        else if (action == "compact")
        {
            Compact = !Compact;
            Mini.Document->SetClass("compact", Compact);
            Mini.Document->SetClass("draggable", Compact);
            Mini.Text("compact", Compact ? "\uE740" : "\uE73F");
            RefreshPlayer();
            ShowQueue(false);
        }
        else if (action == "minimize-studio")
            ShowWindow(Editor.Handle, SW_MINIMIZE);
        else if (action == "pin")
            SetPinned(!Pinned);
        else if (action == "studio")
            OpenStudio();
        else if (action == "close-studio")
            Editor.OnClose();
        else if (action == "import")
        {
            if (AudioJob.valid())
            {
                CancelAudio.request_stop();
                Editor.Text("import-state", "取消中");
                return;
            }
            const auto path = Dialog(false);
            if (!path.empty())
                Import(path);
        }
        else if (action == "export")
            Export();
        else if (action.starts_with("studio-"))
            StudioAction(action.substr(7));
        else if (action == "library" || action == "dismiss")
            ShowQueue(action == "library" && !QueueVisible);
        else if (action.starts_with("track-"))
        {
            ShowQueue(false);
            Choose(std::stoul(action.substr(6)));
        }
        else if (action == "repeat")
            CycleMode();
        else if (action == "previous" || action == "next")
            Step(action == "previous" ? BackEnd::TrackChange::Previous : BackEnd::TrackChange::Next);
        else if (action == "play")
        {
            if (Performance.Playing())
            {
                Performance.Pause();
                RefreshPlayer();
            }
            else
                Play(true);
        }
    }

    void OverlayWindow::FindScores()
    {
        // 兼容直接分发、从根工程生成、从 FrontEnd 目录单独生成三种位置。
        auto candidate = Host.Base;
        for (int i = 0; i < 5; ++i, candidate = candidate.parent_path())
        {
            if (fs::is_directory(candidate / "score"))
            {
                ScoreRoot = candidate / "score";
                break;
            }
        }
        if (ScoreRoot.empty())
        {
            ScoreRoot = Host.Base / "score";
            return;
        }
        for (const auto& file : fs::directory_iterator(ScoreRoot))
        {
            if (file.is_regular_file() && IsExtension(file.path(), L".param") && file.path().stem() != L"谱面模板")
                Files.push_back(file.path());
        }
        std::sort(Files.begin(), Files.end());
        const auto example = std::find_if(Files.begin(), Files.end(), [](const auto& p) { return p.stem() == Example; });
        if (example != Files.end())
            std::rotate(Files.begin(), example, example + 1);
    }

    bool OverlayWindow::Choose(size_t index)
    {
        const bool resume = Performance.Playing();
        if (index >= Files.size() || !Performance.Select(Files[index]))
        {
            RefreshPlayer();
            Notify("无法读取这份琴谱");
            return false;
        }
        if (QueueVisible && Selected != index)
        {
            Mini.Get("track-" + std::to_string(Selected)).SetClass("chosen", false);
            Mini.Get("track-" + std::to_string(index)).SetClass("chosen", true);
        }
        Selected = index;
        if (resume)
            Play(false);
        else
            RefreshPlayer();
        return true;
    }

    void OverlayWindow::Step(BackEnd::TrackChange change)
    {
        const auto target = Order.Target(Selected, Files.size(), change);
        if (!target)
            return;
        // 自然结束时 Player 已回到曲首。手动切歌则由 Choose 保留原播放状态。
        if (change == BackEnd::TrackChange::Finished)
        {
            if (*target == Selected || Choose(*target))
                Play(false);
        }
        else
            Choose(*target);
    }

    void OverlayWindow::CycleMode()
    {
        switch (Order.Cycle())
        {
        case BackEnd::PlayMode::Loop:
            Mini.Text("repeat", "\uE8EE");
            Notify("列表循环");
            break;
        case BackEnd::PlayMode::RepeatOne:
            Mini.Text("repeat", "\uE8ED");
            Notify("单曲循环");
            break;
        case BackEnd::PlayMode::StopAfterOne:
            Mini.Text("repeat", "\uE71A");
            Notify("单曲终止");
            break;
        case BackEnd::PlayMode::Shuffle:
            Mini.Text("repeat", "\uE8B1");
            Notify("随机播放");
            break;
        }
    }

    void OverlayWindow::Play(bool bringToFront)
    {
        switch (Performance.Play(bringToFront))
        {
        case BackEnd::StartResult::GameMissing:
            Notify("请先启动《无限暖暖》并进入演奏界面");
            break;
        case BackEnd::StartResult::HigherIntegrity:
            Notify("游戏权限高于播放器，无法发送按键");
            break;
        case BackEnd::StartResult::NotForeground:
            Notify("请将《无限暖暖》切到前台后重试");
            break;
        case BackEnd::StartResult::NoScore:
            OpenStudio();
            break;
        case BackEnd::StartResult::Started:
            HideNoticeAt = 0;
            Mini.Get("notice").SetClass("hidden", true);
            break;
        }
        RefreshPlayer();
    }

    void OverlayWindow::Seek(int x, bool finished)
    {
        if (Performance.Playing())
        {
            ResumeAfterSeek = true;
            Performance.Pause();
        }
        auto& bar = Mini.Get("seek");
        if (x >= 0 && bar.GetClientWidth() > 0)
        {
            const double fraction = std::clamp((x - bar.GetAbsoluteLeft()) / bar.GetClientWidth(), 0.f, 1.f);
            Performance.Seek(int(Performance.Current().LengthMs * fraction));
        }
        if (finished && ResumeAfterSeek)
        {
            ResumeAfterSeek = false;
            Play(false);
        }
        RefreshTime();
    }

    void OverlayWindow::RefreshPlayer()
    {
        const auto& song = Performance.Current();
        auto title = song.Title;
        auto detail = song.Instrument;
        if (title.ends_with("-指弹"))
        {
            title.resize(title.size() - std::string("-指弹").size());
            detail += "  ·  指弹";
        }
        if (Compact)
            detail = " · " + detail;
        else
            detail += "  ·  " + std::to_string(song.Bpm) + " BPM";
        Mini.Text("song", title.empty() ? "还没有琴谱" : title);
        Mini.Text("detail", title.empty() ? (Compact ? " · 请先导入音乐" : "打开制谱工坊，导入音乐") : detail);
        Mini.Text("length", TimeText(song.LengthMs));
        Mini.Text("play", Performance.Playing() ? "\uE769" : "\uF5B0");
        RefreshTime();
    }

    void OverlayWindow::RefreshTime()
    {
        const int position = Performance.Position();
        if (position / 1000 != DisplayedSecond)
        {
            Mini.Text("elapsed", TimeText(position));
            DisplayedSecond = position / 1000;
        }
        const double percent = 100.0 * position / std::max(1, Performance.Current().LengthMs);
        Mini.Get("filled").SetProperty("width", std::format("{:.3f}%", percent));

        // 按播放进度计算角度，暂停时停转，回到曲首时照片正立。
        if (!Compact)
        {
            constexpr int turnMs = 20'000;
            const double angle = 360.0 * (position % turnMs) / turnMs;
            Mini.Get("portrait-image").SetProperty("transform", std::format("rotate({:.3f}deg)", angle));
        }
        Mini.Dirty = true;
    }

    void OverlayWindow::ShowQueue(bool visible)
    {
        if (visible)
        {
            Mini.Text("count", std::format("我的琴谱   {}", Files.size()));
            std::string items;
            for (size_t i = 0; i < Files.size(); ++i)
            {
                items += std::format("<button class='item truncate{}' id='track-{}'>{:02}　{}</button>",
                                     i == Selected ? " chosen" : "", i, i + 1, Escape(BackEnd::Utf8(Files[i].stem())));
            }
            Mini.Get("tracks").SetInnerRML(items);
            if (Files.empty())
                Notify("先从制谱工坊导入音乐");
        }
        QueueVisible = visible;
        Mini.Get("queue").SetClass("hidden", !visible);
        const int height = Compact ? CompactHeight + (visible ? QueueHeight : 0) : PlayerHeight;
        Mini.SetDesignSize({PlayerWidth, height});
        Mini.Dirty = true;
    }

    void OverlayWindow::Notify(const std::string& text)
    {
        Mini.Text("notice-text", text);
        Mini.Get("notice").SetClass("hidden", false);
        HideNoticeAt = GetTickCount64() + 3000;
    }

    void OverlayWindow::OpenStudio()
    {
        Performance.Pause();
        RefreshPlayer();
        if (!Editor.Handle)
        {
            SetupStudio();
            Editor.OnClose = [this] { CancelAudio.request_stop(); ShowWindow(Editor.Handle, SW_HIDE); };
            Editor.OnDrop = [this](const auto& path) { Import(path); };
            const auto& track = Performance.Current();
            if (const auto midi = FindSourceMidi(ScoreRoot / "midi", track); !midi.empty())
            {
                for (const auto& profile : Instrument::All())
                    if (profile.Name == track.Instrument)
                        Workshop.Instrument = profile.Id;
                Import(midi);
            }
        }
        Editor.Show();
    }

    void OverlayWindow::ShowMessage(const std::string& text, bool error)
    {
        Editor.Text("message", text);
        Editor.Get("message").SetClass("error", error);
    }

    fs::path OverlayWindow::Dialog(bool save)
    {
        Performance.Pause();
        RefreshPlayer();
        wchar_t file[32768]{};
        const auto folder = save ? ScoreRoot : ScoreRoot / "midi";
        if (save)
        {
            const auto instrument = fs::u8path(Instrument::Name(Workshop.Instrument)).wstring();
            const auto name = Workshop.Source.stem().wstring() + L" - " + instrument + L".param";
            if (name.size() < std::size(file)) wcscpy_s(file, name.c_str());
        }
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = Editor.Handle;
        dialog.lpstrFile = file;
        dialog.nMaxFile = DWORD(std::size(file));
        dialog.lpstrInitialDir = folder.c_str();
        dialog.lpstrFilter = save ? L"WarmNote 琴谱\0*.param\0" :
            L"音乐文件\0*.mid;*.midi;*.wav;*.mp3\0伴奏音频\0*.wav;*.mp3\0MIDI 文件\0*.mid;*.midi\0";
        dialog.lpstrDefExt = save ? L"param" : L"mid";
        dialog.Flags = OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
        const bool chosen = (save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog)) != FALSE;
        return chosen ? fs::path(file) : fs::path{};
    }

    void OverlayWindow::Export()
    {
        if (AudioJob.valid()) return;
        auto path = Dialog(true);
        if (path.empty())
            return;
        Interpreter::MidiToParamReport report;
        const auto error = Workshop.Export(path, report);
        if (!error.empty())
            return ShowMessage(error, true);
        auto it = std::find(Files.begin(), Files.end(), path);
        if (it == Files.end())
        {
            Files.push_back(path);
            it = Files.end() - 1;
        }
        Performance.Pause();
        ShowQueue(false);
        if (!Choose(it - Files.begin()))
            return ShowMessage("琴谱已保存，播放器加载失败", true);
        ShowMessage(std::format("已加入曲库。共 {} 次按键，{} 条记录。", report.WrittenNoteCount, report.RecordCount));
    }
}
