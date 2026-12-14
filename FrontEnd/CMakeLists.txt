cmake_minimum_required(VERSION 3.24)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(WarmNoteFrontEnd LANGUAGES C CXX RC)
else()
    enable_language(C)
endif()
if(NOT WIN32 OR NOT MSVC)
    message(FATAL_ERROR "悬浮播放器需要 Windows 和 MSVC。")
endif()

# 固定源码包，单独配置前端时也能离线构建。
include(FetchContent)
set(BUILD_SHARED_LIBS OFF)
foreach(dep ZLIB BZIP2 PNG HARFBUZZ BROTLI)
    set(FT_DISABLE_${dep} ON CACHE BOOL "Build only the required FreeType modules")
endforeach()
FetchContent_Declare(freetype
    URL "${CMAKE_CURRENT_SOURCE_DIR}/third_party/freetype-2.14.1.tar.gz"
    URL_HASH SHA256=44bd69d1f0750603410cfd4f26f1c5523c5a3a087a2dfa8639b757dc7c6677be
    OVERRIDE_FIND_PACKAGE)
FetchContent_MakeAvailable(freetype)
target_compile_options(freetype PRIVATE /utf-8)
add_library(Freetype::Freetype ALIAS freetype)
FetchContent_Declare(rmlui
    URL "${CMAKE_CURRENT_SOURCE_DIR}/third_party/RmlUi-6.3.tar.gz"
    URL_HASH SHA256=d977298bb6147610e5984d5db85ddf284020d655a8713913f6982074f1dbdede)
FetchContent_MakeAvailable(rmlui)

# 只使用官方的渲染和输入适配器，两个独立窗口由 WarmNote 管理。
add_library(warmnote_rml STATIC
    "${rmlui_SOURCE_DIR}/Backends/RmlUi_Renderer_DX11.cpp"
    "${rmlui_SOURCE_DIR}/Backends/RmlUi_Platform_Win32.cpp")
target_include_directories(warmnote_rml SYSTEM PUBLIC "${rmlui_SOURCE_DIR}/Backends")
target_compile_definitions(warmnote_rml PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00 NUM_MSAA_SAMPLES=4)
target_link_libraries(warmnote_rml PUBLIC RmlUi::Core d3d11 dxgi d3dcompiler imm32)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    include(../cmake/WarmNoteModules.cmake)
endif()

add_executable(WarmNoteOverlay WIN32 main.cpp OverlayWindow.cpp StudioView.cpp Desktop.cpp WindowFrame.cpp
    ../resources/WarmNote.rc)
# 在本地化 MSVC 的头文件依赖输出未被 Ninja 识别时，入口也必须使用最新的窗口对象大小。
set_property(SOURCE main.cpp OverlayWindow.cpp StudioView.cpp Desktop.cpp APPEND PROPERTY OBJECT_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Desktop.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/OverlayWindow.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/../BackEnd/Studio.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/../BackEnd/Instrument/InstrumentProfile.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/../BackEnd/Converter/ConversionPlan.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/../BackEnd/Midi/MidiSong.h")
target_include_directories(WarmNoteOverlay PRIVATE ../resources)
target_compile_options(WarmNoteOverlay PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/W4;/permissive-;/utf-8>")
target_link_options(WarmNoteOverlay PRIVATE "/MANIFESTUAC:level='requireAdministrator' uiAccess='false'")
target_link_libraries(WarmNoteOverlay PRIVATE warmnote_rml warmnote_music warmnote_playback
    windowscodecs ole32 shell32 comdlg32 shcore dcomp)

# 单独改 RML 或样式后，构建目标也会更新资源，不必重新链接程序。
add_custom_target(WarmNoteResources
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/ui" "$<TARGET_FILE_DIR:WarmNoteOverlay>/ui"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${rmlui_SOURCE_DIR}/LICENSE.txt" "$<TARGET_FILE_DIR:WarmNoteOverlay>/RmlUi-LICENSE.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${freetype_SOURCE_DIR}/docs/FTL.TXT" "$<TARGET_FILE_DIR:WarmNoteOverlay>/FreeType-LICENSE.txt"
    VERBATIM)
add_dependencies(WarmNoteOverlay WarmNoteResources)
