#include "InstrumentStrategies.h"

#include <algorithm>

namespace Arranger::Strategies
{
    int WindfeatherDrum::Pad(int pitch)
    {
        switch (pitch)
        {
        case 35:
        case 36:
            return 0;
        case 37:
        case 38:
        case 39:
        case 40:
        case 41:
        case 43:
        case 45:
            return 1;
        case 42:
        case 44:
        case 46:
        case 47:
        case 48:
        case 50:
        case 51:
        case 53:
        case 59:
            return 2;
        case 49:
        case 52:
        case 55:
        case 57:
            return 3;
        default:
            return -1;
        }
    }

    // F/L 较强的第二次击打会晚约 200～300 ms。先把密集重音改为短击，
    // 再按鼓类去重，避免同一时刻已有踩镲时重复触发。
    void WindfeatherDrum::ShortenBusyRolls(std::vector<Candidate>& events, std::string_view pads, int bpm)
    {
        std::vector<size_t> accents;
        for (const auto& e : events)
            if (e.Note.Key == pads[3]) accents.push_back(e.Note.Slot);
        if (accents.empty()) return;
        std::ranges::sort(accents);
        accents.erase(std::unique(accents.begin(), accents.end()), accents.end());
        for (auto& e : events)
        {
            auto& note = e.Note;
            if (note.Key != pads[3]) continue;
            const auto it = std::lower_bound(accents.begin(), accents.end(), note.Slot);
            const auto close = [bpm](size_t gap) { return gap * 60000ULL < 1000ULL * bpm; };
            if ((it != accents.begin() && close(note.Slot - *(it - 1))) ||
                (it + 1 != accents.end() && close(*(it + 1) - note.Slot)))
            {
                note.Key = pads[2];
                note.Pitch = Lane(2);
            }
        }
    }

    // 先按鼓类去重、取舍，再分手，避免同一鼓点被左右手各打一遍。
    void WindfeatherDrum::AssignHands(Interpreter::ParamPlan& plan, std::string_view pads)
    {
        if (pads.size() != 8) return;
        std::array<std::optional<size_t>, 4> previous{};
        std::array<bool, 4> lastRight{};
        size_t slot = 0;
        int balance = 0;
        for (auto& note : plan.Notes)
        {
            if (note.Slot != slot)
            {
                slot = note.Slot;
                balance = 0;
            }
            const size_t pad = pads.find(note.Key);
            const bool repeat = previous[pad] && (slot - *previous[pad]) * 60000ULL <= 300ULL * plan.Report.OutputBpm;
            const bool preferRight = repeat ? !lastRight[pad] : pad >= 2;
            const bool right = balance == 0 ? preferRight : balance > 0;
            balance += right ? -1 : 1;
            previous[pad] = slot;
            lastRight[pad] = right;
            if (right)
            {
                note.Key = pads[pad + 4];
                note.Pitch = Lane(int(pad) + 4);
            }
        }
    }
}
