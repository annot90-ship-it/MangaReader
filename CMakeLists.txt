cmake_minimum_required(VERSION 3.20)

project(MangaReader LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT WIN32)
    message(FATAL_ERROR "MangaReader currently targets Windows 10/11.")
endif()

add_executable(MangaReader
    src/main.cpp
)

target_compile_definitions(MangaReader PRIVATE UNICODE _UNICODE)
target_link_libraries(MangaReader PRIVATE sapi ole32 user32 gdi32 windowsapp)
