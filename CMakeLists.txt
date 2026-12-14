cmake_minimum_required(VERSION 3.24)

project(WarmNote LANGUAGES CXX RC)

if(NOT MSVC)
    message(FATAL_ERROR "WarmNote 需要 MSVC 编译器。")
endif()

find_package(OpenCV 5 REQUIRED COMPONENTS core)

include(cmake/WarmNoteModules.cmake)

# 只有根工程的截图功能依赖 OpenCV，前端可单独构建。
add_library(warmnote_backend STATIC BackEnd/Screenshot.cpp)
target_include_directories(warmnote_backend PUBLIC ${OpenCV_INCLUDE_DIRS})
target_compile_options(warmnote_backend PRIVATE /W4 /permissive- /utf-8)
target_link_libraries(warmnote_backend PUBLIC warmnote_playback warmnote_music Gdi32 ${OpenCV_LIBS})

add_executable(WarmNote
        Cli/main.cpp
        resources/WarmNote.rc
)

target_include_directories(WarmNote PRIVATE resources)
target_compile_options(WarmNote PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/W4;/permissive-;/utf-8>")
target_link_libraries(WarmNote PRIVATE warmnote_backend)

option(WARMNOTE_BUILD_FRONTEND "构建悬浮播放器和制谱工坊" ON)
if(WARMNOTE_BUILD_FRONTEND)
    add_subdirectory(FrontEnd)
endif()
