# SPDX-License-Identifier: BSD-3-Clause
#
# Shared library around the simulated clock driver:
#   Linux:   libclk_sim_<target>.so
#   Windows: clk_sim_<target>.dll

set(_lib clk_sim_${CLOCK_TARGET_DIR})

add_library(${_lib} SHARED clk_sim.c clk_sim_lock.c)
set_target_properties(${_lib} PROPERTIES
    C_VISIBILITY_PRESET hidden
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib
    ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib
)
# ckc_host_mmio.h and ckc_mmio.h: raw access to the simulated registers.
target_include_directories(${_lib}
    PUBLIC include
    PRIVATE ${PROJECT_SOURCE_DIR}/host $<TARGET_PROPERTY:ckc,INCLUDE_DIRECTORIES>
)
target_compile_definitions(${_lib} PRIVATE
    CLK_SIM_TARGET_NAME=${CLOCK_TARGET}
    CLK_SIM_ENTRY_NAME=${_lib}_get_api
)
target_link_libraries(${_lib} PRIVATE ckc_tool)

# Without the names of internal functions, unless the build is for debugging. The DLLs of clang and
# MSVC have none: theirs are in the .pdb.
set(_strip $<$<OR:$<CONFIG:Release>,$<CONFIG:MinSizeRel>>:-s>)

if(WINSDK_DIR)
    # LLVM and the Windows SDK only; see cmake/windows-sdk.cmake.
    target_sources(${_lib} PRIVATE winsdk/winsdk_rt.c)
elseif(MINGW)
    # The name MSVC gives it, and no DLLs of the compiler beside it.
    set_target_properties(${_lib} PROPERTIES PREFIX "")
    target_link_options(${_lib} PRIVATE -static -Wl,--exclude-all-symbols ${_strip})
elseif(NOT WIN32)
    find_package(Threads REQUIRED)
    # Only clk_sim_<target>_get_api is exported; the symbols of the static libraries stay hidden.
    target_link_options(${_lib} PRIVATE -Wl,--exclude-libs,ALL -Wl,--no-undefined ${_strip})
    target_link_libraries(${_lib} PRIVATE Threads::Threads)
endif()
