#pragma once
#include "Desktop.h"
#include "PlaybackOrder.h"
#include "Player.h"
#include "Studio.h"
#include <deque>
#include <future>

namespace FrontEnd
{
    class OverlayWindow final : public Rml::EventListener
    {
    public:
        int Run(HINSTANCE instance);
        ~OverlayWindow() override { CancelAudio.request_stop(); }

    private:
        void ProcessEvent(Rml::Event& event) override;
        void Dispatch(const std::string& action);
        void FindScores();
        bool Choose(size_t index);
        void Step(BackEnd::TrackChange change);
        void CycleMode();
        void Play(bool bringToFront);
        void SetPinned(bool enable);
        void Seek(int x, bool finished);
        void RefreshPlayer();
        void RefreshTime();
        void ShowQueue(bool visible);
        void Notify(const std::string& text);
        void OpenStudio();
        void SetupStudio();
        void StudioAction(const std::string& action);
        void Import(const fs::path& path);
        void FinishAudioImport();
        void DisplaySource();
        void Export();
        void ShowMessage(const std::string& text, bool error = false);
        void UpdatePreview();
        void UpdateInstrument(const std::string& error);
        void UpdateTimeline();
        fs::path Dialog(bool save);

        // Desktop 先构造，保证两个面板各自释放渲染资源后才关闭 RmlUi。
        Desktop Host;
        Panel Mini;
        Panel Editor;
        BackEnd::Player Performance;
        BackEnd::Studio Workshop;
        struct AudioResult { BackEnd::Studio Input; std::string Error; };
        std::future<AudioResult> AudioJob;
        std::stop_source CancelAudio;
        int Zoom = 1;
        int Page = 0;
        enum class RollView { Original, Quantized, Arranged };
        RollView View = RollView::Quantized;
        Interpreter::ParamPlan Arrangement;
        double PreviewSeconds = 0;
        fs::path ScoreRoot;
        std::vector<fs::path> Files;
        std::deque<std::string> Actions;
        size_t Selected = 0;
        bool Pinned = true;
        BackEnd::PlaybackOrder Order;
        bool Compact = false;
        bool QueueVisible = false;
        bool ResumeAfterSeek = false;
        bool Exit = false;
        ULONGLONG HideNoticeAt = 0;
        int DisplayedSecond = -1;
    };
}
