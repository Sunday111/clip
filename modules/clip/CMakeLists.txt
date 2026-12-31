cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/clip/command.hpp)
add_library(clip INTERFACE ${module_source_files})
set_generic_compiler_options(clip INTERFACE)
target_include_directories(clip INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(clip INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
