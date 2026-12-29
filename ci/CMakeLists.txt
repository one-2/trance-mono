cmake_minimum_required(VERSION 3.22.1)
project(mono-ci CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(SRC ${CMAKE_CURRENT_SOURCE_DIR}/../src)

# The flags TranceTracker gives MONO (native/CMakeLists.txt): -O3, no fast-math. Both engines get the same.
add_compile_options(-O3 -fno-fast-math)

file(GLOB LEMUS_MODEL ${SRC}/sh101/*.cpp)
add_library(lemus STATIC ${SRC}/engine.cpp ${LEMUS_MODEL})
target_include_directories(lemus PUBLIC ${SRC})
# engine.cpp keeps TranceTracker's include "../va-voice.h"; from sh101/ that path is src/va-voice.h.
target_include_directories(lemus PRIVATE ${SRC}/sh101)

add_library(mz101 STATIC ${SRC}/mz101/engine.cpp ${SRC}/mz101/sh101/Engine.cpp)
target_include_directories(mz101 PUBLIC ${SRC})

foreach(engine lemus mz101)
    add_executable(bench_${engine} bench.cpp)
    target_link_libraries(bench_${engine} PRIVATE ${engine})
    if(ANDROID)
        # A static binary runs on the arm64 Linux runner, as TranceTracker's pt-bench does.
        target_link_options(bench_${engine} PRIVATE -static)
    else()
        add_executable(check_${engine} check.cpp)
        target_link_libraries(check_${engine} PRIVATE ${engine} ${CMAKE_DL_LIBS})
        add_executable(sound_${engine} sound.cpp)
        target_link_libraries(sound_${engine} PRIVATE ${engine})
    endif()
endforeach()
