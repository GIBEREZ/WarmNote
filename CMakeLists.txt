cmake_minimum_required(VERSION 3.24)

project(WarmNote LANGUAGES CXX RC)

if(NOT MSVC)
    message(FATAL_ERROR "WarmNote 需要 MSVC 编译器。")
endif()

include(cmake/WarmNoteModules.cmake)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Cli/main.cpp")
    add_executable(WarmNote Cli/main.cpp resources/WarmNote.rc)
    target_include_directories(WarmNote PRIVATE resources)
    warmnote_configure_target(WarmNote)
    target_link_libraries(WarmNote PRIVATE warmnote_music warmnote_playback)
endif()

option(WARMNOTE_BUILD_FRONTEND "构建悬浮播放器和制谱工坊" ON)
if(WARMNOTE_BUILD_FRONTEND)
    add_subdirectory(FrontEnd)
endif()
