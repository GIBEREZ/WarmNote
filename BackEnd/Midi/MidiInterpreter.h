#pragma once

#include "MidiSong.h"

namespace Interpreter
{
    struct MidiInterpretOptions
    {
        bool ApplySustainPedal = true;
        bool StrictNotePairing = false;
    };

    // 将原始事件解释为速度表、拍号、调号和已经配对的完整音符。
    class MidiFileInterpreter
    {
      public:
        [[nodiscard]] int Interpret(const MidiFile& midi_file, MidiSong& midi_song,
                                    const MidiInterpretOptions& options = {});
        [[nodiscard]] const MidiError& GetLastError() const;

      private:
        [[nodiscard]] int BuildTempoMap(const MidiFile& midi_file, MidiSong& midi_song);
        [[nodiscard]] int BuildTimeSignatures(const MidiFile& midi_file, MidiSong& midi_song);
        [[nodiscard]] int BuildKeySignatures(const MidiFile& midi_file, MidiSong& midi_song);
        [[nodiscard]] int BuildNotes(const MidiFile& midi_file, MidiSong& midi_song);
        void SetError(MidiErrorCode code, std::optional<std::size_t> track_index, const std::string& message);

        MidiInterpretOptions Options;
        MidiError LastError;
    };
}
