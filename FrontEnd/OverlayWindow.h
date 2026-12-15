#pragma once
#include "Desktop.h"
#include "PlaybackOrder.h"
#include "Player.h"
#include "Studio.h"
#include "Arranger/InstrumentFit.h"
#include <array>
#include <atomic>
#include <deque>
#include <future>
#include <optional>
#include <stop_token>

namespace FrontEnd
{
    class OverlayWindow final : public Rml::EventListener
    {
      public:
        int Run(HINSTANCE instance);
        ~OverlayWindow() override
        {
            CancelFit.request_stop();
            CancelListen.request_stop();
        }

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
        void SetAdvanced(bool visible);
        void ResetSuggestion();
        bool EditArrangement(const std::string& action);
        void UpdateArrangementControls(const std::string& error);
        void Import(const fs::path& path);
        void DisplaySource();
        void Export();
        void ShowMessage(const std::string& text, bool error = false);
        void UpdatePreview();
        void UpdateInstrument(const std::string& error);
        void UpdateTimeline();
        void CompareInstruments();
        void StartFit();
        void UpdateFitProgress();
        void UpdateFitGrids();
        void FitAction(const std::string& action);
        void PollFit();
        void ShowFitRows();
        void UpdateFitSelection();
        void CloseFit();
        enum class FileAction
        {
            OpenMidi,
            SaveScore
        };
        fs::path Dialog(FileAction action);

        // Desktop 先构造，保证两个面板各自释放渲染资源后才关闭 RmlUi。
        Desktop Host;
        Panel Mini;
        Panel Editor;
        BackEnd::Player Performance;
        BackEnd::Studio Workshop;
        bool AdvancedOpen = false;
        bool ManualArrangement = false;
        std::optional<Interpreter::MidiToParamOptions> BeforeSuggestion;
        // 后台任务结束后才销毁进度计数器。
        std::atomic_size_t FitProgress{0};
        size_t DisplayedFitProgress = 0;
        std::future<Arranger::GridComparisons> FitJob;
        std::future<std::string> ListenJob;
        std::stop_source CancelFit, CancelListen;
        static constexpr std::array GridSizes{1, 2, 4, 8, 16};
        Arranger::GridComparisons FitResults;
        int FitGrid = 4;
        int FitInstrument = 0; // 手动点选后跟随乐器，未点选时跟随推荐。
        size_t FitIndex = 0;
        bool FitOpen = false, ShowTimbres = false;
        int Zoom = 1;
        int Page = 0;
        enum class RollView
        {
            Original,
            Quantized,
            Arranged
        };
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
