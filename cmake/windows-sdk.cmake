# SPDX-License-Identifier: BSD-3-Clause
#
# Toolchain file: the DLLs of clk_sim/ with LLVM and the Windows SDK only, without Visual C++.
# clk_sim/winsdk/ stands in for the part of its C runtime the DLLs need. That is not enough for
# programs, so build the target clk_sim_<chip> and nothing else.
#
# scripts/build-lib.ps1 -Toolchain clang-sdk sets:
#   WINSDK_DIR, WINSDK_VERSION   e.g. C:/Program Files (x86)/Windows Kits/10 and 10.0.26100.0
#   WINSDK_ARCH                  x64 or arm64
#   CMAKE_C_COMPILER             clang.exe

set(CMAKE_TRY_COMPILE_PLATFORM_VARIABLES WINSDK_DIR WINSDK_VERSION WINSDK_ARCH)
foreach(_var WINSDK_DIR WINSDK_VERSION WINSDK_ARCH)
    if(NOT ${_var})
        message(FATAL_ERROR "${_var} is not set; use scripts/build-lib.ps1 -Toolchain clang-sdk")
    endif()
endforeach()

if(WINSDK_ARCH STREQUAL "x64")
    set(CMAKE_C_COMPILER_TARGET x86_64-pc-windows-msvc)
elseif(WINSDK_ARCH STREQUAL "arm64")
    set(CMAKE_C_COMPILER_TARGET aarch64-pc-windows-msvc)
else()
    message(FATAL_ERROR "WINSDK_ARCH must be x64 or arm64, not ${WINSDK_ARCH}")
endif()

# CMake wants a resource compiler with clang; the one of LLVM is beside it.
if(NOT CMAKE_RC_COMPILER)
    get_filename_component(_dir "${CMAKE_C_COMPILER}" DIRECTORY)
    set(CMAKE_RC_COMPILER "${_dir}/llvm-rc.exe" CACHE FILEPATH "" FORCE)
endif()

# There is no startup code for the test programs of CMake.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
# No msvcrt.lib or libcmt.lib
set(CMAKE_MSVC_RUNTIME_LIBRARY "")
set(CMAKE_C_STANDARD_LIBRARIES "-lucrt -lkernel32" CACHE STRING "")

# -nostdlibinc: clang shall not use the headers of a Visual Studio it finds.
# -ffreestanding: stdint.h of clang, as the SDK has none; see also winsdk_rt.c.
set(_flags "-nostdlibinc -ffreestanding -isystem \"${CMAKE_CURRENT_LIST_DIR}/../clk_sim/winsdk/include\"")
foreach(_dir ucrt shared um)
    string(APPEND _flags " -isystem \"${WINSDK_DIR}/Include/${WINSDK_VERSION}/${_dir}\"")
endforeach()
set(CMAKE_C_FLAGS_INIT "${_flags}")

set(_flags "-Xlinker /nodefaultlib")
foreach(_dir ucrt um)
    string(APPEND _flags " -L\"${WINSDK_DIR}/Lib/${WINSDK_VERSION}/${_dir}/${WINSDK_ARCH}\"")
endforeach()
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${_flags}")
