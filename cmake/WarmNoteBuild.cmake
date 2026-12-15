include_guard(DIRECTORY)

# 只配置自有目标。RmlUi、FreeType 和 Windows 资源编译器沿用自己的参数。
function(warmnote_configure_target target)
    target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/W4;/permissive-;/utf-8>")

    # 本地化的 /showIncludes 输出有时无法被 Ninja 识别。
    # 额外跟踪跨模块的结构体和接口，防止增量构建混用新旧对象布局。
    if(MSVC AND CMAKE_GENERATOR MATCHES "Ninja" AND ARGN)
        get_target_property(sources ${target} SOURCES)
        list(FILTER sources INCLUDE REGEX "[.]cpp$")
        set(headers)
        foreach(header IN LISTS ARGN)
            list(APPEND headers "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../${header}")
        endforeach()
        set_property(SOURCE ${sources} APPEND PROPERTY OBJECT_DEPENDS "${headers}")
    endif()
endfunction()

set(warmnote_profile_headers
    BackEnd/Instrument/InstrumentProfile.h
    BackEnd/Instrument/InstrumentRegistry.h)
set(warmnote_studio_headers
    ${warmnote_profile_headers}
    BackEnd/Studio.h
    BackEnd/Midi/MidiSong.h
    BackEnd/Converter/ConversionPlan.h
    BackEnd/Arranger/InstrumentFit.h
    BackEnd/Audio/SampleBank.h)
