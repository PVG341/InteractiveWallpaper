cmake_minimum_required(VERSION 3.20)
project(WallpaperEngine VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT WIN32)
    message(FATAL_ERROR "Chi ho tro Windows.")
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/shell/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/shell/bin")

add_subdirectory(core)
add_subdirectory(tools/workerw_test)
add_subdirectory(tools/gifrenderer_test)
add_subdirectory(tools/inputhook_test)