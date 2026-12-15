#pragma once

#include "ConversionPlan.h"
#include "Midi/MidiSong.h"

namespace Interpreter
{
    // 根据声部和目标乐器编曲，通过播放器校验后保存 V1 琴谱。
    class MidiToParamConverter
    {
      public:
        [[nodiscard]] int Convert(const MidiSong& midi_song, const std::filesystem::path& output_path,
                                  const MidiToParamOptions& options = {}, MidiToParamReport* report = nullptr);
        [[nodiscard]] const MidiError& GetLastError() const;

      private:
        MidiError LastError;
    };
}
