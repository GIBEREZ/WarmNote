# 根工程和单独配置的前端共用这些目标，测试及实机工具按需构建。
enable_testing()
add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../BackEnd" BackEnd)
