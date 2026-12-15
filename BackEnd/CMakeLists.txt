# 根工程与 FrontEnd 单独构建时使用相同的动作层、谱面解析和计时实现。
include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/WarmNoteAddActionLayer.cmake")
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

add_library(warmnote_music STATIC
    Studio.cpp Audio/AudioImporter.cpp Audio/Transcriber.cpp
    Arranger/Quantizer.cpp Arranger/Arranger.cpp Arranger/Harp.cpp Arranger/WindfeatherDrum.cpp
    Instrument/InstrumentMapper.cpp
    Converter/MidiToParamConverter.cpp Converter/ParamWriter.cpp)
target_link_libraries(warmnote_music PUBLIC warmnote_midi warmnote_instruments PRIVATE warmnote_playback
    mfplat mfreadwrite mfuuid ole32)

foreach(target warmnote_instruments warmnote_playback warmnote_midi warmnote_music)
    target_include_directories(${target} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_features(${target} PUBLIC cxx_std_20)
    target_compile_definitions(${target} PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
        WARMNOTE_ENABLE_LOGGING=$<BOOL:${WARMNOTE_ENABLE_LOGGING}>)
    target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
endforeach()

# 本地化的 MSVC 输出可能让 Ninja 漏掉部分头文件依赖。
set_property(SOURCE Studio.cpp Arranger/Arranger.cpp Arranger/Harp.cpp Arranger/WindfeatherDrum.cpp
    Converter/MidiToParamConverter.cpp Converter/ParamWriter.cpp APPEND PROPERTY OBJECT_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Studio.h" "${CMAKE_CURRENT_SOURCE_DIR}/Converter/ConversionPlan.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/Arranger/Quantizer.h" "${CMAKE_CURRENT_SOURCE_DIR}/Arranger/InstrumentStrategies.h")
set_property(SOURCE Audio/AudioImporter.cpp Audio/Transcriber.cpp Studio.cpp APPEND PROPERTY OBJECT_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Audio/AudioImporter.h")
set_property(SOURCE Instrument/InstrumentRegistry.cpp Instrument/InstrumentMapper.cpp
    Core.cpp Control.cpp Score.cpp Player.cpp Studio.cpp Arranger/Arranger.cpp Arranger/Harp.cpp Arranger/WindfeatherDrum.cpp
    Converter/MidiToParamConverter.cpp Converter/ParamWriter.cpp ${WARMNOTE_ACTION_LAYER_SOURCES}
    APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Instrument/InstrumentProfile.h")
