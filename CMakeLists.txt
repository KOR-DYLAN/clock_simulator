# SPDX-License-Identifier: BSD-3-Clause

cmake_minimum_required(VERSION 3.20)

include(${CMAKE_CURRENT_LIST_DIR}/options.cmake)

project(clock-simulator VERSION 1.0.0 LANGUAGES C)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# GCC, Clang with its GNU command line (on Windows clang.exe with the Windows SDK), or MSVC (cl.exe).
# clang-cl.exe is none of them: use clang.exe.
if(CMAKE_C_COMPILER_ID STREQUAL "MSVC")
    set(_msvc ON)
elseif(CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$" AND NOT CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    set(_msvc OFF)
else()
    message(FATAL_ERROR "Use GCC, Clang (on Windows clang, not clang-cl) or MSVC, not ${CMAKE_C_COMPILER}")
endif()

if(WIN32 AND NOT MINGW)
    # The Windows SDK marks the functions of the C standard library as deprecated.
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
endif()

if(_msvc)
    # C4701 (maybe uninitialized) does not see that a value is only used when the call returned 0.
    add_compile_options(/W4 /wd4701 /utf-8 /permissive-)
    # cl.exe does not know the inline assembler of the drivers; they take this barrier instead.
    add_compile_options(/FIintrin.h)
    add_compile_definitions(CONFIG_MMIO_FENCE=_ReadWriteBarrier)
else()
    add_compile_options(
        -Wall
        -Wextra
        -Wpedantic
        -Wcast-align
        -Wcast-qual
        -Wconversion
        -Wdeclaration-after-statement
        -Wformat=2
        -Wmissing-prototypes
        -Wold-style-definition
        -Wpointer-arith
        -Wredundant-decls
        -Wshadow
        -Wsign-conversion
        -Wstrict-prototypes
        -Wundef
        -Wvla
        -Wwrite-strings
    )
endif()

if(CLOCK_STACK_USAGE)
    if(_msvc)
        message(FATAL_ERROR "CLOCK_STACK_USAGE needs GCC or Clang")
    endif()
    add_compile_options(-fstack-usage)
endif()

if(CLOCK_SANITIZE_ADDRESS)
    if(_msvc)
        add_compile_options(/fsanitize=address)
        add_link_options(/INCREMENTAL:NO)
    else()
        add_compile_options(-fsanitize=address -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address)
    endif()
endif()

if(CLOCK_SHARED_LIB)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

message(STATUS "CLOCK_TARGET=${CLOCK_TARGET}")

# clock_glob_sources(<variable> <directory>...)
#
# Collects the C files of the directories. Of files with the same name, only the first one is taken:
# with the directory of the chipset first, its file takes the place of the common one.
function(clock_glob_sources out)
    set(_names)
    set(_sources)
    foreach(_dir ${ARGN})
        file(GLOB _files CONFIGURE_DEPENDS ${_dir}/*.c)
        foreach(_file ${_files})
            get_filename_component(_name ${_file} NAME)
            if(NOT _name IN_LIST _names)
                list(APPEND _names ${_name})
                list(APPEND _sources ${_file})
            endif()
        endforeach()
    endforeach()
    set(${out} ${_sources} PARENT_SCOPE)
endfunction()

add_subdirectory(drivers)
add_subdirectory(host)
if(CLOCK_SHARED_LIB)
    add_subdirectory(clk_sim)
endif()
add_subdirectory(tools)
if(CLOCK_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
