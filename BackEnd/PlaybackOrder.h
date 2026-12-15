#pragma once

#include <algorithm>
#include <numeric>
#include <optional>
#include <random>
#include <vector>

namespace BackEnd
{
    enum class PlayMode
    {
        Loop,
        RepeatOne,
        StopAfterOne,
        Shuffle
    };
    enum class TrackChange
    {
        Finished,
        Previous,
        Next
    };

    // 只决定目标曲目。暂停、失焦和加载失败都不触发自动切歌。
    class PlaybackOrder
    {
      public:
        PlayMode Mode() const { return CurrentMode; }

        PlayMode Cycle()
        {
            switch (CurrentMode)
            {
            case PlayMode::Loop:
                CurrentMode = PlayMode::RepeatOne;
                break;
            case PlayMode::RepeatOne:
                CurrentMode = PlayMode::StopAfterOne;
                break;
            case PlayMode::StopAfterOne:
                CurrentMode = PlayMode::Shuffle;
                break;
            case PlayMode::Shuffle:
                CurrentMode = PlayMode::Loop;
                break;
            }
            Order.clear();
            return CurrentMode;
        }

        std::optional<size_t> Target(size_t current, size_t count, TrackChange change)
        {
            if (current >= count) return {};
            if (change == TrackChange::Finished)
            {
                if (CurrentMode == PlayMode::StopAfterOne) return {};
                if (CurrentMode == PlayMode::RepeatOne) return current;
            }
            const bool previous = change == TrackChange::Previous;
            if (CurrentMode != PlayMode::Shuffle || count == 1)
                return previous ? (current + count - 1) % count : (current + 1) % count;

            // 从当前曲目开始洗牌。手动选曲或曲库变化时重新生成顺序。
            if (Order.empty() || RoundSize != count || Order[Position] != current)
            {
                RoundSize = count;
                Order.resize(count);
                std::iota(Order.begin(), Order.end(), size_t{0});
                std::swap(Order.front(), Order[current]);
                std::shuffle(Order.begin() + 1, Order.end(), Random);
                Position = 0;
            }
            if (previous)
            {
                if (Position == 0)
                {
                    // 没有更早的历史时，从当前轮的末尾回退。
                    Order.resize(count);
                    std::rotate(Order.begin(), Order.end() - 1, Order.end());
                }
                else
                    --Position;
            }
            else if (++Position == Order.size())
            {
                // 保留上一轮供回退，新一轮的首曲避开刚刚播完的曲目。
                if (Position > count)
                {
                    Order.erase(Order.begin(), Order.begin() + count);
                    Position -= count;
                }
                Order.resize(count * 2);
                auto first = Order.begin() + count;
                std::iota(first, Order.end(), size_t{0});
                std::shuffle(first, Order.end(), Random);
                if (*first == current)
                    std::iter_swap(first, first + std::uniform_int_distribution<size_t>(1, count - 1)(Random));
            }
            return Order[Position];
        }

      private:
        PlayMode CurrentMode = PlayMode::Loop;
        std::mt19937 Random{std::random_device{}()};
        std::vector<size_t> Order;
        size_t Position = 0;
        size_t RoundSize = 0;
    };
}
