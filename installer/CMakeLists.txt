cmake_minimum_required(VERSION 3.20)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
project(MawGramSetup LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(MawGramSetup WIN32
    maw_installer.cpp
    resource.rc
    app.manifest
)

set_target_properties(MawGramSetup PROPERTIES
    OUTPUT_NAME "MawGram-setup-x64"
)

if(MSVC)
    target_compile_options(MawGramSetup PRIVATE /utf-8 /W3 /O2)
    target_compile_definitions(MawGramSetup PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

target_link_libraries(MawGramSetup PRIVATE
    gdiplus
    dwmapi
    shlwapi
    shell32
    ole32
    uuid
    advapi32
    user32
    gdi32
    msimg32
)
