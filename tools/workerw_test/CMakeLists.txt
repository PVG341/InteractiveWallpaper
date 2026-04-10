add_executable(WorkerWTest WorkerWTest.cpp)

target_include_directories(WorkerWTest PRIVATE
    ${CMAKE_SOURCE_DIR}/core/include
    ${CMAKE_SOURCE_DIR}/core/src
)

target_link_libraries(WorkerWTest PRIVATE
    user32 gdi32 dwmapi d2d1 dwrite
    windowscodecs ole32 uuid Shcore
)

target_compile_options(WorkerWTest PRIVATE /W3 /utf-8)

set_target_properties(WorkerWTest PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/shell/bin"
)
