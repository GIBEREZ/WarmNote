# 根工程与 FrontEnd 单独构建时使用相同的动作层、谱面解析和计时实现。
include(../cmake/WarmNoteBuild.cmake)
include(../cmake/WarmNoteAddActionLayer.cmake)
option(WARMNOTE_ENABLE_LOGGING "Enable WarmNote stderr logging" ON)
set(WARMNOTE_ACTION_LAYER_SOURCES)
set(WARMNOTE_ACTION_LAYER_TYPES)
set(WARMNOTE_ACTION_LAYER_DECLARATIONS)
set(WARMNOTE_ACTION_LAYER_REGISTRY)

warmnote_add_action_layer(KeyCodeInput KeyCodeInputLayer)
warmnote_add_action_layer(Hold KeyCodeInputLayer)
warmnote_add_action_layer(Tremolo TremoloLayer)
foreach(action PowerChord AutoPlay SwitchMode Distortion PitchBend Drum Tap Shake)
    warmnote_add_action_layer(${action} SpecialKeyLayer)
endforeach()

set(WARMNOTE_GENERATED_INCLUDE_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
foreach(file action_layer_declaration action_layer_registry)
    configure_file("../cmake/${file}.h.in" "${WARMNOTE_GENERATED_INCLUDE_DIR}/${file}.h" @ONLY)
endforeach()

include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/WarmNoteInstruments.cmake")
set(instrument_data "${WARMNOTE_GENERATED_INCLUDE_DIR}/instrument_data.inc")
warmnote_generate_instruments("${CMAKE_CURRENT_SOURCE_DIR}/../instruments" "${instrument_data}")

add_library(warmnote_instruments STATIC Instrument/InstrumentRegistry.cpp)
# 显式跟踪生成文件，避免 Ninja 未识别本地化的 MSVC 头文件依赖输出。
set_property(SOURCE Instrument/InstrumentRegistry.cpp APPEND PROPERTY OBJECT_DEPENDS "${instrument_data}")
target_include_directories(warmnote_instruments PRIVATE "${WARMNOTE_GENERATED_INCLUDE_DIR}")

add_library(warmnote_playback STATIC
    Core.cpp Control.cpp Score.cpp GameWindow.cpp Player.cpp
    ${WARMNOTE_ACTION_LAYER_SOURCES})
target_include_directories(warmnote_playback PRIVATE "${WARMNOTE_GENERATED_INCLUDE_DIR}")
target_link_libraries(warmnote_playback PUBLIC warmnote_instruments User32 Advapi32)

add_library(warmnote_midi STATIC
    Midi/MidiBytes.cpp Midi/MidiFileReader.cpp Midi/MidiFileWriter.cpp
    Midi/MidiTempoMap.cpp Midi/MidiInterpreter.cpp)

set(warmnote_fit_sources
    Arranger/InstrumentFit.cpp Arranger/FitScoring.cpp Arranger/AutoArrangement.cpp)
add_library(warmnote_music STATIC
    Studio.cpp Instrument/InstrumentMapper.cpp
    Audio/AudioImporter.cpp Audio/Transcriber.cpp
    Audio/SampleBank.cpp Audio/SampleMixer.cpp
    Arranger/Quantizer.cpp Arranger/Arranger.cpp Arranger/Harp.cpp Arranger/WindfeatherDrum.cpp
    ${warmnote_fit_sources}
    Converter/MidiToParamConverter.cpp Converter/ParamWriter.cpp)
target_link_libraries(warmnote_music PUBLIC warmnote_midi warmnote_instruments PRIVATE warmnote_playback
    mfplat mfreadwrite mfuuid ole32 windowsapp)

foreach(target warmnote_instruments warmnote_playback warmnote_midi warmnote_music)
    target_include_directories(${target} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_features(${target} PUBLIC cxx_std_20)
    target_compile_definitions(${target} PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
        WARMNOTE_ENABLE_LOGGING=$<BOOL:${WARMNOTE_ENABLE_LOGGING}>)
endforeach()

warmnote_configure_target(warmnote_instruments ${warmnote_profile_headers})
warmnote_configure_target(warmnote_midi
    BackEnd/Midi/MidiFile.h BackEnd/Midi/MidiSong.h BackEnd/Midi/MidiTempoMap.h)
warmnote_configure_target(warmnote_playback ${warmnote_profile_headers}
    BackEnd/Player.h BackEnd/Core.h BackEnd/Control.h BackEnd/Score.h
    BackEnd/ActionLayer/KeyCodeInputLayer.h BackEnd/ActionLayer/SpecialKeyLayer.h
    BackEnd/ActionLayer/TremoloLayer.h)
warmnote_configure_target(warmnote_music BackEnd/Audio/AudioImporter.h ${warmnote_studio_headers}
    BackEnd/Arranger/Arranger.h BackEnd/Arranger/InstrumentStrategies.h
    BackEnd/Arranger/Quantizer.h BackEnd/Arranger/FitScoring.h BackEnd/Arranger/AutoArrangement.h)
