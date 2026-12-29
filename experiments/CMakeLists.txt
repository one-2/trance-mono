cmake_minimum_required(VERSION 3.22.1)
project(lemus-experiments CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# SRC_DIR: a copy of src/ that x.py made (the base or a variant). XFLAGS: the variant's compiler flags.
if(NOT SRC_DIR)
    message(FATAL_ERROR "SRC_DIR is not set")
endif()
set(CI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../ci)
separate_arguments(XFLAGS_LIST UNIX_COMMAND "${XFLAGS}")

# The base flags are those of ci/CMakeLists.txt. XFLAGS come after them, so they win.
add_compile_options(-O3 -fno-fast-math ${XFLAGS_LIST})
add_link_options(${XFLAGS_LIST})

file(GLOB LEMUS_MODEL ${SRC_DIR}/sh101/*.cpp)
add_library(lemus STATIC ${SRC_DIR}/engine.cpp ${LEMUS_MODEL})
target_include_directories(lemus PUBLIC ${SRC_DIR} ${CI_DIR} ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(lemus PRIVATE ${SRC_DIR}/sh101)

foreach(tool xbench xrender)
    add_executable(${tool} ${tool}.cpp)
    target_link_libraries(${tool} PRIVATE lemus)
    if(ANDROID)
        target_link_options(${tool} PRIVATE -static)
    endif()
endforeach()

if(XSTATS)
    add_executable(xstats xstats.cpp)
    target_link_libraries(xstats PRIVATE lemus)
    target_include_directories(xstats PRIVATE ${SRC_DIR}/sh101)
endif()

if(XCHECK)
    add_executable(xcheck ${CI_DIR}/check.cpp)
    target_link_libraries(xcheck PRIVATE lemus ${CMAKE_DL_LIBS})
endif()
