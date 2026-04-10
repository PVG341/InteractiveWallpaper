

add_executable(GifRendererTest GifRendererTest.cpp)
 
target_include_directories(GifRendererTest PRIVATE
    ${CMAKE_SOURCE_DIR}/core/include
    ${CMAKE_SOURCE_DIR}/core/src
)
 
target_link_libraries(GifRendererTest PRIVATE
    user32 gdi32 dwmapi d2d1 dwrite
    windowscodecs ole32 uuid Shcore
)
 
target_compile_options(GifRendererTest PRIVATE /W3 /utf-8)
 
set_target_properties(GifRendererTest PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/shell/bin"
)
 