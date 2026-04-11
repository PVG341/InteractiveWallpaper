add_library(WallpaperCore SHARED
    src/WallpaperCore.cpp
    src/WorkerW.cpp
    src/GifRenderer.cpp
    src/InputHook.cpp
)

target_include_directories(WallpaperCore
    PUBLIC  include
    PRIVATE src
)

target_link_libraries(WallpaperCore PRIVATE
    user32 gdi32 dwmapi d2d1 dwrite windowscodecs ole32 uuid Shcore
)

target_compile_options(WallpaperCore PRIVATE /W3 /utf-8)

set_target_properties(WallpaperCore PROPERTIES
    OUTPUT_NAME "WallpaperCore"
    PREFIX ""
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/shell/bin"
)