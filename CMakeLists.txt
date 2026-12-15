cmake_minimum_required(VERSION 3.20)

project(MangaReader LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(MangaReader
    src/main.cpp
)

if(WIN32)
    target_link_libraries(MangaReader PRIVATE sapi ole32)
endif()
