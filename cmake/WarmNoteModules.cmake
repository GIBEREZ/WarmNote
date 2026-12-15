# 根工程和独立构建的前端共用演奏后端。
include("${CMAKE_CURRENT_LIST_DIR}/WarmNoteBuild.cmake")
add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../BackEnd" BackEnd)

# 测试工程仅保留在本地，公开源码可以独立配置。
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/../test/CMakeLists.txt")
    enable_testing()
    add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../test" test)
endif()
