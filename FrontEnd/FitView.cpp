#include "OverlayWindow.h"
#include "Instrument/InstrumentRegistry.h"

#include "Studio/PreviewOutput.h"
#include "Studio/StudioUi.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace FrontEnd
{
    namespace
    {
        // 暂停开放全曲试听。按钮刷新和动作分发共用此开关。
        constexpr bool FullSongPreviewEnabled = false;

        std::string Percent(double x)
        {
            return std::to_string(std::lround(x * 100)) + "%";
        }

        std::string Explain(const Arranger::Fit& row, bool canRefine)
        {
            const auto& report = row.Plan.Report;
            std::string reason = row.Drum ? "鼓点保留 " : "旋律保留 ";
            reason += Percent(row.Retention);
            if (row.Retention < .8)
                return reason + (row.Drum ? "，部分鼓点无法映射或被合并。" : "，可先减少伴奏或调整复音。");
            if (row.Timing < .65)
                return reason +
                       (canRefine ? "，但起音偏差较大。可尝试更细的量化。" : "，但起音偏差较大。当前已是最细量化。");
            if (row.Drum) return reason + "，按左右手八键评估，不与旋律乐器比较。";
            if (row.Pitch < .75) return reason + "，音程变化较多。可尝试自动移调或更宽的音域。";
            if (row.Texture < .35)
                reason += "，伴奏简化较多";
            else if (row.Texture >= .75 && report.SelectedNoteCount > report.MelodyCount && report.MelodyCount)
                reason += "，保留了较多伴奏";
            else if (row.Pitch >= .95)
                reason += "，旋律走向接近原曲";
            if (row.Rendered && row.Sound.Clarity < .6)
                reason += "。伴奏或余音可能盖住新音";
            else if (row.Rendered && row.Sound.Articulation < .8)
                reason += "。部分音可能发得太短";
            else if (row.Rendered && row.Sound.Clarity >= .85)
                reason += "，起音清晰";
            return reason + "。";
        }

        std::string PlanSummary(const Arranger::Fit& row)
        {
            const auto& report = row.Plan.Report;
            auto status = std::format("{} · {}/{} 音", row.Drum ? "鼓点" : "成谱", report.WrittenNoteCount,
                                      report.SelectedNoteCount);
            if (row.Drum) return status + " · 手动八键";

            status += std::format(" · 移调 {:+}", report.Transpose);
            if (report.FinalTranspose) status += std::format(" / {:+}", *report.FinalTranspose);
            if (!row.Optimized) return status + " · 伴奏与和声 " + Percent(row.Texture);

            // 列出自动编曲采用的调整。
            const auto& settings = row.Settings;
            if (settings.Accidentals != Interpreter::Semitone::Smart)
                status += std::format(" · 半音{}", Semitones[size_t(settings.Accidentals)]);
            if (settings.Polyphony) status += std::format(" · 复音 {}", settings.Polyphony);
            if (!settings.FoldOctaves) status += " · 舍弃越界音";
            if (!settings.Sustain) status += " · 短按";
            return status;
        }
    }

    void OverlayWindow::CompareInstruments()
    {
        if (FitOpen) return;
        FitOpen = true;
        FitInstrument = 0;
        FitGrid = Workshop.Grid > 0 ? Workshop.Grid : 4;
        ShowTimbres = Workshop.Source.empty();
        Editor.Get("comparison").SetClass("hidden", false);
        Editor.Get("fit-card").SetClass("with-grids", !ShowTimbres);
        Editor.Get("fit-rows").SetInnerRML("");
        Editor.Get("fit-head").SetInnerRML("");
        Editor.Get("fit-toggle").SetClass("hidden", true);
        Editor.Text("fit-context", ShowTimbres
                                       ? "正在整理乐器信息…"
                                       : "正在评估各档量化精度，完成后一起显示。");
        UpdateFitSelection();
        if (!FitJob.valid())
            StartFit();
        else
            Editor.Text("fit-result", "正在结束上次评估…");
    }

    void OverlayWindow::StartFit()
    {
        CancelFit = {};
        FitProgress = 0;
        DisplayedFitProgress = 0;
        UpdateFitProgress();
        try
        {
            auto input = Workshop;
            if (BeforeSuggestion) input.Settings = *BeforeSuggestion;
            input.Grid = FitGrid;
            FitJob = std::async(
                std::launch::async, Arranger::CompareGrids, std::move(input),
                ScoreRoot.parent_path() / "instruments" / "samples", std::span<const int>(GridSizes),
                CancelFit.get_token(), [count = &FitProgress](size_t completed) { count->store(completed); },
                ManualArrangement ? Arranger::FitMode::Manual : Arranger::FitMode::Automatic);
        }
        catch (const std::exception&)
        {
            CloseFit();
            ShowMessage("无法启动乐器评估", true);
        }
    }

    void OverlayWindow::UpdateFitProgress()
    {
        DisplayedFitProgress = FitProgress.load();
        Editor.Text("fit-result",
                    std::format("{}  ·  已完成 {} / {} 件乐器", Workshop.Source.empty() ? "乐器信息" : "评估全部量化",
                                DisplayedFitProgress, Instrument::All().size()));
    }

    void OverlayWindow::CloseFit()
    {
        if (!FitOpen) return;
        FitOpen = false;
        CancelFit.request_stop();
        CancelListen.request_stop();
        FitResults.clear();
        Editor.Get("comparison").SetClass("hidden", true);
        Editor.Dirty = true;
    }

    void OverlayWindow::PollFit()
    {
        using namespace std::chrono_literals;
        if (FitOpen && FitJob.valid() && !CancelFit.stop_requested() && FitProgress.load() != DisplayedFitProgress)
            UpdateFitProgress();
        if (FitJob.valid() && FitJob.wait_for(0ms) == std::future_status::ready)
        {
            const bool cancelled = CancelFit.stop_requested();
            try
            {
                auto result = FitJob.get();
                if (FitOpen && !cancelled)
                {
                    FitResults = std::move(result);
                    ShowFitRows();
                }
            }
            catch (const std::exception&)
            {
                if (!cancelled)
                {
                    CloseFit();
                    ShowMessage("评估失败，请检查源文件和本机可用内存", true);
                }
            }
            // 快速关闭再打开时，旧任务退完后才开始新一批。
            if (FitOpen && cancelled) StartFit();
        }
        if (ListenJob.valid() && ListenJob.wait_for(0ms) == std::future_status::ready)
        {
            std::string message;
            try
            {
                message = ListenJob.get();
            }
            catch (const std::exception&)
            {
                message = "试听失败";
            }
            if (FitOpen)
            {
                UpdateFitSelection();
                if (!CancelListen.stop_requested()) Editor.Text("fit-status", message);
            }
        }
    }

    void OverlayWindow::FitAction(const std::string& action)
    {
        if (!FitOpen) return;
        if (action == "close") return CloseFit();
        if (action.starts_with("grid-") && !Workshop.Source.empty())
        {
            const auto grid = std::stoi(action.substr(5));
            if (grid == FitGrid || std::ranges::find(GridSizes, grid) == GridSizes.end()) return;
            CancelListen.request_stop();
            FitGrid = grid;
            ShowTimbres = false;
            if (FitResults.empty()) return UpdateFitGrids();
            return ShowFitRows();
        }
        if (FitResults.empty()) return;
        const auto& comparison = FitResults.at(FitGrid);
        if (action == "toggle" && !Workshop.Source.empty() && !comparison.Rows.empty())
        {
            ShowTimbres = !ShowTimbres;
            return ShowFitRows();
        }
        if (action.starts_with("row-"))
        {
            const auto i = std::stoul(action.substr(4));
            if (i >= comparison.Rows.size()) return;
            FitInstrument = comparison.Rows[i].Id;
            if (i == FitIndex) return;
            CancelListen.request_stop();
            FitIndex = i;
            return UpdateFitSelection();
        }
        if (FitIndex >= comparison.Rows.size()) return;
        const auto& row = comparison.Rows[FitIndex];
        if (action == "apply" && row.Score >= 0)
        {
            ResetSuggestion();
            Workshop.SelectInstrument(row.Id);
            if (row.Optimized) BeforeSuggestion = Workshop.Settings;
            row.ApplyTo(Workshop);
            const bool needPads = row.Drum && !Workshop.Settings.DrumEnabled;
            CloseFit();
            if (needPads) SetAdvanced(true);
            View = needPads ? RollView::Quantized : RollView::Arranged;
            UpdatePreview();
            if (needPads) ShowMessage("请先在游戏中切到手动八键，确认后在下方启用鼓位");
        }
        else if (FullSongPreviewEnabled && action == "listen" && row.Rendered)
        {
            if (ListenJob.valid())
                CancelListen.request_stop();
            else
            {
                Performance.Pause();
                RefreshPlayer();
                CancelListen = {};
                try
                {
                    ListenJob =
                        std::async(std::launch::async, Listen, comparison.Catalog, row, CancelListen.get_token());
                }
                catch (const std::exception&)
                {
                    return Editor.Text("fit-status", "无法启动试听");
                }
            }
            UpdateFitSelection();
        }
    }

    void OverlayWindow::ShowFitRows()
    {
        const auto& comparison = FitResults.at(FitGrid);
        FitIndex = 0;
        int recommendedScore = 0;
        Editor.Get("fit-toggle").SetClass("hidden", Workshop.Source.empty());
        Editor.Text("fit-toggle", ShowTimbres ? "适配评分" : "音色特征");
        Editor.Get("fit-head")
            .SetInnerRML(
                ShowTimbres
                    ? "<span class='fit-name'>乐器</span><span>建议复音</span><span>起音</span><span>有效时长</span>"
                      "<span>尾音能量</span><span>亮度指数</span><span>循环音数</span><span "
                      "class='fit-method'>键位</span>"
                    : "<span class='fit-name'>乐器</span><span>适配分</span><span>保留率</span><span>旋律走向</span>"
                      "<span>节奏</span><span>清晰度</span><span>发音覆盖</span><span "
                      "class='fit-method'>评估方式</span>");
        std::string rows;
        const auto chosen = comparison.Recommendation;
        for (size_t i = 0; i < comparison.Rows.size(); ++i)
        {
            const auto& row = comparison.Rows[i];
            const bool recommended = chosen == row.Id;
            if (recommended) recommendedScore = row.Score;
            if (row.Id == (FitInstrument ? FitInstrument : chosen)) FitIndex = i;
            const bool ok = row.Score >= 0;
            const auto method = !ok        ? (!Instrument::Find(row.Id)->DefaultLayout() && !row.Drum ? "键位待核实"
                                              : row.Drum                                              ? "无可用鼓轨"
                                                                                                      : "未成谱")
                                : row.Drum ? "节奏评估"
                                : comparison.AcousticRanking ? "综合评估"
                                                             : "规则评估";
            if (ShowTimbres)
            {
                const auto* profile = Instrument::Find(row.Id);
                std::string keys = row.Drum                    ? "手动八键"
                                   : !profile->DefaultLayout() ? "待核实"
                                   : profile->Layouts.size() > 1
                                       ? "14 / 21 键"
                                       : std::format("{} 键", profile->DefaultLayout()->RowC.size() * 7);
                rows +=
                    std::format("<button id='fit-row-{}' class='fit-row'><span class='fit-name'>{}</span>"
                                "<span class='fit-score'>{}</span><span>{}</span><span>{}</span><span>{}</span>"
                                "<span>{}</span><span>{}</span><span class='fit-method'>{}</span></button>",
                                i, profile->Name,
                                profile->SuggestedPolyphony ? std::to_string(*profile->SuggestedPolyphony) : "—",
                                row.Samples ? std::format("{} ms", row.AttackMs) : "—",
                                row.Samples ? std::format("{:.2f} s", row.AudibleMs / 1000.) : "—",
                                row.Samples ? Percent(row.TailShare) : "—",
                                row.Samples ? std::format("{:.1f}", 100 * row.Brightness) : "—",
                                row.Samples ? std::to_string(row.Loops) : "—", keys);
                continue;
            }
            rows += std::format("<button id='fit-row-{}' class='fit-row{}'><span class='fit-name'>{}{}</span>"
                                "<span class='fit-score'>{}</span><span>{}</span><span>{}</span><span>{}</span>"
                                "<span>{}</span><span>{}</span><span class='fit-method'>{}</span></button>",
                                i, recommended ? " suggested" : "", Instrument::Name(row.Id),
                                recommended ? "  ·  推荐" : "", ok ? std::to_string(row.Score) : "—",
                                ok ? Percent(row.Retention) : "—", ok && !row.Drum ? Percent(row.Pitch) : "—",
                                ok ? Percent(row.Timing) : "—", row.Rendered ? Percent(row.Sound.Clarity) : "—",
                                row.Rendered ? Percent(row.Sound.Articulation) : "—", method);
        }
        Editor.Get("fit-rows").SetInnerRML(rows);
        if (ShowTimbres)
        {
            Editor.Text("fit-result", "音色特征");
            Editor.Text("fit-context", "建议复音是编曲时默认同时按下的键数上限。暂无数据的项目显示为 —。");
            return UpdateFitSelection();
        }
        std::string title =
            chosen ? std::format("推荐 {}  ·  {} 分", Instrument::Name(chosen), recommendedScore) : "暂不推荐旋律乐器";
        if (!chosen && !comparison.Rows.empty() && comparison.Rows.front().Score >= 0)
            title += comparison.Rows.front().Timing < .65 && FitGrid < GridSizes.back() ? " · 可试更细量化"
                                                                                        : " · 可调整声部或移调";
        Editor.Text("fit-result", title);
        Editor.Text("fit-context", std::format("{} · 工坊 1/{} · {} · 风翎鼓单独评分",
                                               ManualArrangement ? "手动编曲" : "自动编曲", Workshop.Grid * 4,
                                               comparison.Inferred ? "高音线估算" : "选定主旋律"));
        UpdateFitSelection();
    }

    void OverlayWindow::UpdateFitGrids()
    {
        if (Workshop.Source.empty()) return;
        const int id = FitResults.empty() ? 0 : FitResults.at(FitGrid).Rows.at(FitIndex).Id;
        Editor.Text("fit-grid-title", id ? std::format("量化对比 · {}", Instrument::Name(id)) : "量化精度");
        for (const auto grid : GridSizes)
        {
            const auto key = "fit-grid-" + std::to_string(grid);
            auto label = std::format("1/{}", grid * 4);
            // 不同精度的排名会变化，跨档比较始终根据乐器编号查分。
            if (id)
            {
                const auto& candidates = FitResults.at(grid).Rows;
                const auto row = std::ranges::find(candidates, id, &Arranger::Fit::Id);
                if (row != candidates.end()) label += row->Score >= 0 ? std::format(" · {}分", row->Score) : " · —";
            }
            Editor.Text(key, label);
            Editor.Get(key).SetClass("selected", grid == FitGrid);
        }
    }

    void OverlayWindow::UpdateFitSelection()
    {
        UpdateFitGrids();
        const bool busy = ListenJob.valid();
        Editor.Text("fit-listen", !busy ? "全曲试听" : CancelListen.stop_requested() ? "正在停止" : "停止试听");
        if (FitResults.empty())
        {
            Enable(Editor.Get("fit-apply"), false);
            Enable(Editor.Get("fit-listen"), false);
            Editor.Text("fit-detail", "");
            return Editor.Text("fit-status", "");
        }
        const auto& rows = FitResults.at(FitGrid).Rows;
        for (size_t i = 0; i < rows.size(); ++i)
            Editor.Get("fit-row-" + std::to_string(i)).SetClass("selected", i == FitIndex);
        const auto& row = rows.at(FitIndex);
        Enable(Editor.Get("fit-apply"), row.Score >= 0);
        Enable(Editor.Get("fit-listen"),
               FullSongPreviewEnabled && row.Rendered && (!busy || !CancelListen.stop_requested()));
        const auto name = Instrument::Name(row.Id);
        std::string detail(name);
        if (!ShowTimbres && row.Score >= 0)
            detail += "   ·   " + Explain(row, FitGrid < GridSizes.back());
        else if (ShowTimbres && row.Samples)
            detail += std::format("   ·   起音 {} ms   ·   有效时长 {:.2f} s   ·   尾音能量 {}",
                                  row.AttackMs, row.AudibleMs / 1000., Percent(row.TailShare));
        Editor.Text("fit-detail", detail);
        std::string status = row.Unavailable;
        if (Workshop.Source.empty())
            status = "导入 MIDI 后可比较乐器适配度";
        else if (busy)
            status = CancelListen.stop_requested() ? "正在停止试听"
                                                   : std::format("正在试听 {}", name);
        else if (row.Score >= 0)
            status = PlanSummary(row);
        Editor.Text("fit-status", status);
    }
}
