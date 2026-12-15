#include "MidiInterpreter.h"

#include <algorithm>
#include <deque>
#include <utility>

namespace Interpreter
{
    int MidiFileInterpreter::Interpret(const MidiFile& midi_file, MidiSong& midi_song,
                                       const MidiInterpretOptions& options)
    {
        LastError = {};
        Options = options;
        if (midi_file.Tracks.empty())
        {
            SetError(MidiErrorCode::InvalidArgument, std::nullopt, "MIDI文件没有可解释的轨道。");
            return -1;
        }

        MidiSong interpreted_song;
        interpreted_song.Format = midi_file.Format;
        interpreted_song.TimeDivision = midi_file.TimeDivision;
        interpreted_song.TrackNames.reserve(midi_file.Tracks.size());
        for (const MidiTrack& track : midi_file.Tracks)
        {
            interpreted_song.TrackNames.push_back(track.Name);
            if (!track.Events.empty())
            {
                interpreted_song.EndTick = std::max(interpreted_song.EndTick, track.Events.back().AbsoluteTick);
            }
        }

        if (BuildTempoMap(midi_file, interpreted_song) != 0 || BuildTimeSignatures(midi_file, interpreted_song) != 0 ||
            BuildKeySignatures(midi_file, interpreted_song) != 0 || BuildNotes(midi_file, interpreted_song) != 0)
        {
            return -1;
        }

        for (std::size_t i = 0; i < midi_file.Tracks.size(); ++i)
        {
            const auto& events = midi_file.Tracks[i].Events;
            if (!events.empty())
                interpreted_song.DurationMicroseconds =
                    std::max(interpreted_song.DurationMicroseconds,
                             interpreted_song.TempoFor(i).TickToMicroseconds(events.back().AbsoluteTick));
        }
        midi_song = std::move(interpreted_song);
        return 0;
    }

    const MidiError& MidiFileInterpreter::GetLastError() const
    {
        return LastError;
    }

    int MidiFileInterpreter::BuildTempoMap(const MidiFile& midi_file, MidiSong& midi_song)
    {
        struct OrderedTempoEvent
        {
            MidiTempoEvent Event;
            std::size_t TrackIndex = 0;
            std::size_t SequenceIndex = 0;
        };

        std::vector<OrderedTempoEvent> ordered_events;
        for (std::size_t track_index = 0; track_index < midi_file.Tracks.size(); ++track_index)
        {
            for (const MidiEvent& event : midi_file.Tracks[track_index].Events)
            {
                const auto* meta = std::get_if<MidiMetaEvent>(&event.Data);
                if (meta == nullptr || meta->Type != 0x51)
                {
                    continue;
                }
                if (meta->Data.size() != 3)
                {
                    if (Options.StrictNotePairing)
                    {
                        SetError(MidiErrorCode::InvalidEventData, track_index, "Set Tempo事件长度必须为3。");
                        return -1;
                    }
                    continue;
                }

                const std::uint32_t tempo = (static_cast<std::uint32_t>(meta->Data[0]) << 16) |
                                            (static_cast<std::uint32_t>(meta->Data[1]) << 8) |
                                            static_cast<std::uint32_t>(meta->Data[2]);
                if (tempo == 0)
                {
                    SetError(MidiErrorCode::InvalidEventData, track_index, "Set Tempo事件的速度不能为0。");
                    return -1;
                }
                ordered_events.push_back({MidiTempoEvent{event.AbsoluteTick, tempo}, track_index, event.SequenceIndex});
            }
        }

        std::stable_sort(ordered_events.begin(), ordered_events.end(),
                         [](const OrderedTempoEvent& left, const OrderedTempoEvent& right)
                         {
                             if (left.Event.AbsoluteTick != right.Event.AbsoluteTick)
                             {
                                 return left.Event.AbsoluteTick < right.Event.AbsoluteTick;
                             }
                             if (left.TrackIndex != right.TrackIndex)
                             {
                                 return left.TrackIndex < right.TrackIndex;
                             }
                             return left.SequenceIndex < right.SequenceIndex;
                         });

        if (midi_file.Format == MidiFormat::IndependentTracks)
        {
            std::vector<std::vector<MidiTempoEvent>> tracks(midi_file.Tracks.size());
            for (const auto& item : ordered_events)
                tracks[item.TrackIndex].push_back(item.Event);
            midi_song.TrackTempos.resize(tracks.size());
            for (std::size_t i = 0; i < tracks.size(); ++i)
            {
                if (midi_song.TrackTempos[i].Build(midi_file.TimeDivision, tracks[i]) != 0)
                {
                    SetError(MidiErrorCode::InvalidTimeDivision, i, "无法建立独立序列速度表。");
                    return -1;
                }
            }
            return 0;
        }

        std::vector<MidiTempoEvent> tempo_events;
        tempo_events.reserve(ordered_events.size());
        for (const OrderedTempoEvent& event : ordered_events)
        {
            tempo_events.push_back(event.Event);
        }
        if (midi_song.TempoMap.Build(midi_file.TimeDivision, tempo_events) != 0)
        {
            SetError(MidiErrorCode::InvalidTimeDivision, std::nullopt, "无法根据MIDI时间基准建立速度表。");
            return -1;
        }
        return 0;
    }

    int MidiFileInterpreter::BuildTimeSignatures(const MidiFile& midi_file, MidiSong& midi_song)
    {
        struct OrderedTimeSignature
        {
            MidiTimeSignatureEvent Event;
            std::size_t TrackIndex = 0;
            std::size_t SequenceIndex = 0;
        };

        std::vector<OrderedTimeSignature> events;
        for (std::size_t track_index = 0; track_index < midi_file.Tracks.size(); ++track_index)
        {
            for (const MidiEvent& event : midi_file.Tracks[track_index].Events)
            {
                const auto* meta = std::get_if<MidiMetaEvent>(&event.Data);
                if (meta == nullptr || meta->Type != 0x58)
                {
                    continue;
                }
                if (meta->Data.size() != 4 || meta->Data[0] == 0 || meta->Data[1] > 15)
                {
                    SetError(MidiErrorCode::InvalidEventData, track_index, "Time Signature事件数据无效。");
                    return -1;
                }

                MidiTimeSignatureEvent signature;
                signature.AbsoluteTick = event.AbsoluteTick;
                signature.Numerator = meta->Data[0];
                signature.Denominator = static_cast<std::uint16_t>(1U << meta->Data[1]);
                signature.ClocksPerMetronome = meta->Data[2];
                signature.Notated32ndNotesPerQuarter = meta->Data[3];
                events.push_back({signature, track_index, event.SequenceIndex});
            }
        }

        std::stable_sort(events.begin(), events.end(),
                         [](const OrderedTimeSignature& left, const OrderedTimeSignature& right)
                         {
                             if (left.Event.AbsoluteTick != right.Event.AbsoluteTick)
                             {
                                 return left.Event.AbsoluteTick < right.Event.AbsoluteTick;
                             }
                             if (left.TrackIndex != right.TrackIndex)
                             {
                                 return left.TrackIndex < right.TrackIndex;
                             }
                             return left.SequenceIndex < right.SequenceIndex;
                         });

        midi_song.TimeSignatures.clear();
        for (const OrderedTimeSignature& event : events)
        {
            if (!midi_song.TimeSignatures.empty() &&
                midi_song.TimeSignatures.back().AbsoluteTick == event.Event.AbsoluteTick)
            {
                midi_song.TimeSignatures.back() = event.Event;
            }
            else
            {
                midi_song.TimeSignatures.push_back(event.Event);
            }
        }
        if (midi_song.TimeSignatures.empty() || midi_song.TimeSignatures.front().AbsoluteTick != 0)
        {
            midi_song.TimeSignatures.insert(midi_song.TimeSignatures.begin(), MidiTimeSignatureEvent{});
        }
        return 0;
    }

    int MidiFileInterpreter::BuildKeySignatures(const MidiFile& midi_file, MidiSong& midi_song)
    {
        struct OrderedKeySignature
        {
            MidiKeySignatureEvent Event;
            std::size_t TrackIndex = 0;
            std::size_t SequenceIndex = 0;
        };

        std::vector<OrderedKeySignature> events;
        for (std::size_t track_index = 0; track_index < midi_file.Tracks.size(); ++track_index)
        {
            for (const MidiEvent& event : midi_file.Tracks[track_index].Events)
            {
                const auto* meta = std::get_if<MidiMetaEvent>(&event.Data);
                if (meta == nullptr || meta->Type != 0x59)
                {
                    continue;
                }
                if (meta->Data.size() != 2)
                {
                    SetError(MidiErrorCode::InvalidEventData, track_index, "Key Signature事件长度必须为2。");
                    return -1;
                }

                const std::int8_t sharps_or_flats = static_cast<std::int8_t>(meta->Data[0]);
                if (sharps_or_flats < -7 || sharps_or_flats > 7 || meta->Data[1] > 1)
                {
                    SetError(MidiErrorCode::InvalidEventData, track_index, "Key Signature事件数据无效。");
                    return -1;
                }
                events.push_back({MidiKeySignatureEvent{event.AbsoluteTick, sharps_or_flats, meta->Data[1] == 1},
                                  track_index, event.SequenceIndex});
            }
        }

        std::stable_sort(events.begin(), events.end(),
                         [](const OrderedKeySignature& left, const OrderedKeySignature& right)
                         {
                             if (left.Event.AbsoluteTick != right.Event.AbsoluteTick)
                             {
                                 return left.Event.AbsoluteTick < right.Event.AbsoluteTick;
                             }
                             if (left.TrackIndex != right.TrackIndex)
                             {
                                 return left.TrackIndex < right.TrackIndex;
                             }
                             return left.SequenceIndex < right.SequenceIndex;
                         });

        midi_song.KeySignatures.clear();
        for (const OrderedKeySignature& event : events)
        {
            if (!midi_song.KeySignatures.empty() &&
                midi_song.KeySignatures.back().AbsoluteTick == event.Event.AbsoluteTick)
            {
                midi_song.KeySignatures.back() = event.Event;
            }
            else
            {
                midi_song.KeySignatures.push_back(event.Event);
            }
        }
        if (midi_song.KeySignatures.empty() || midi_song.KeySignatures.front().AbsoluteTick != 0)
        {
            midi_song.KeySignatures.insert(midi_song.KeySignatures.begin(), MidiKeySignatureEvent{});
        }
        return 0;
    }

    int MidiFileInterpreter::BuildNotes(const MidiFile& midi_file, MidiSong& midi_song)
    {
        midi_song.Notes.clear();
        for (std::size_t track_index = 0; track_index < midi_file.Tracks.size(); ++track_index)
        {
            std::array<std::deque<MidiNote>, 16 * 128> active_notes;
            std::array<std::vector<MidiNote>, 16> sustained_notes;
            std::array<bool, 16> sustain_enabled{};
            std::uint64_t track_end_tick = 0;

            for (const MidiEvent& event : midi_file.Tracks[track_index].Events)
            {
                track_end_tick = std::max(track_end_tick, event.AbsoluteTick);
                const auto* channel_event = std::get_if<MidiChannelEvent>(&event.Data);
                if (channel_event == nullptr)
                {
                    continue;
                }

                const std::size_t channel = channel_event->Channel;
                if (channel_event->MessageType == MidiChannelMessageType::ControlChange &&
                    channel_event->DataSize == 2 && channel_event->Data[0] == 64 && Options.ApplySustainPedal)
                {
                    const bool pedal_down = channel_event->Data[1] >= 64;
                    if (sustain_enabled[channel] && !pedal_down)
                    {
                        for (MidiNote& note : sustained_notes[channel])
                        {
                            note.EndTick = event.AbsoluteTick;
                            midi_song.Notes.push_back(std::move(note));
                        }
                        sustained_notes[channel].clear();
                    }
                    sustain_enabled[channel] = pedal_down;
                    continue;
                }

                const bool is_note_on = channel_event->MessageType == MidiChannelMessageType::NoteOn &&
                                        channel_event->DataSize == 2 && channel_event->Data[1] != 0;
                const bool is_note_off = channel_event->MessageType == MidiChannelMessageType::NoteOff ||
                                         (channel_event->MessageType == MidiChannelMessageType::NoteOn &&
                                          channel_event->DataSize == 2 && channel_event->Data[1] == 0);
                if (is_note_on)
                {
                    MidiNote note;
                    note.TrackIndex = track_index;
                    note.Channel = channel_event->Channel;
                    note.Pitch = channel_event->Data[0];
                    note.Velocity = channel_event->Data[1];
                    note.StartTick = event.AbsoluteTick;
                    active_notes[channel * 128 + note.Pitch].push_back(note);
                    continue;
                }
                if (!is_note_off || channel_event->DataSize != 2)
                {
                    continue;
                }

                const std::uint8_t pitch = channel_event->Data[0];
                std::deque<MidiNote>& note_queue = active_notes[channel * 128 + pitch];
                if (note_queue.empty())
                {
                    if (Options.StrictNotePairing)
                    {
                        SetError(MidiErrorCode::UnmatchedNoteOff, track_index, "遇到没有对应Note On的Note Off事件。");
                        return -1;
                    }
                    continue;
                }

                MidiNote note = std::move(note_queue.front());
                note_queue.pop_front();
                note.ReleaseVelocity =
                    channel_event->MessageType == MidiChannelMessageType::NoteOff ? channel_event->Data[1] : 0;
                note.KeyReleaseTick = event.AbsoluteTick;
                if (Options.ApplySustainPedal && sustain_enabled[channel])
                {
                    sustained_notes[channel].push_back(std::move(note));
                }
                else
                {
                    note.EndTick = event.AbsoluteTick;
                    midi_song.Notes.push_back(std::move(note));
                }
            }

            for (std::deque<MidiNote>& note_queue : active_notes)
            {
                if (!note_queue.empty() && Options.StrictNotePairing)
                {
                    SetError(MidiErrorCode::UnclosedNoteOn, track_index, "轨道结束时仍存在没有Note Off的Note On事件。");
                    return -1;
                }
                while (!note_queue.empty())
                {
                    MidiNote note = std::move(note_queue.front());
                    note_queue.pop_front();
                    note.KeyReleaseTick = track_end_tick;
                    note.EndTick = track_end_tick;
                    midi_song.Notes.push_back(std::move(note));
                }
            }
            for (std::vector<MidiNote>& notes : sustained_notes)
            {
                for (MidiNote& note : notes)
                {
                    note.EndTick = track_end_tick;
                    midi_song.Notes.push_back(std::move(note));
                }
            }
        }

        std::stable_sort(midi_song.Notes.begin(), midi_song.Notes.end(),
                         [](const MidiNote& left, const MidiNote& right)
                         {
                             if (left.StartTick != right.StartTick)
                             {
                                 return left.StartTick < right.StartTick;
                             }
                             if (left.TrackIndex != right.TrackIndex)
                             {
                                 return left.TrackIndex < right.TrackIndex;
                             }
                             if (left.Channel != right.Channel)
                             {
                                 return left.Channel < right.Channel;
                             }
                             return left.Pitch < right.Pitch;
                         });
        for (const MidiNote& note : midi_song.Notes)
        {
            midi_song.EndTick = std::max(midi_song.EndTick, note.EndTick);
        }
        return 0;
    }

    void MidiFileInterpreter::SetError(const MidiErrorCode code, const std::optional<std::size_t> track_index,
                                       const std::string& message)
    {
        LastError.Code = code;
        LastError.ByteOffset = 0;
        LastError.TrackIndex = track_index;
        LastError.Message = message;
    }
}
