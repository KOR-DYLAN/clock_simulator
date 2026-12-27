# SPDX-License-Identifier: BSD-3-Clause
#
# Host side of the drivers: simulated registers and the tool API (ckc_tool.h).

set(_target_dir ${CMAKE_CURRENT_SOURCE_DIR}/${CLOCK_TARGET_DIR})

# The simulated registers take the place of <driver>_mmio.c inside the driver library.
if(CLOCK_SIMULATION)
    foreach(_driver ckc rst)
        target_sources(${_driver} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/${_driver}_sim_mmio.c)
        target_include_directories(${_driver} PRIVATE . include ${_target_dir})
    endforeach()

    # A register model, for a chip whose registers do more than keep a value.
    file(GLOB _model CONFIGURE_DEPENDS ${_target_dir}/ckc_sim_*.c)
    target_sources(ckc PRIVATE ${_model})
endif()

if(NOT CLOCK_TOOLS)
    return()
endif()

clock_glob_sources(_sources ${_target_dir} ${CMAKE_CURRENT_SOURCE_DIR})
list(FILTER _sources EXCLUDE REGEX "/(ckc|rst)_sim_[a-z]+\\.c$")

# The tool API is a part of the driver as far as its headers go: it reads the clock tree directly.
add_library(ckc_tool STATIC ${_sources})
target_include_directories(ckc_tool
    PUBLIC include
    PRIVATE . ${_target_dir} $<TARGET_PROPERTY:ckc,INCLUDE_DIRECTORIES>
)
target_link_libraries(ckc_tool PUBLIC ckc)
target_compile_definitions(ckc_tool PRIVATE
    $<$<BOOL:${CLOCK_SIMULATION}>:CONFIG_SIMULATION>
    $<$<BOOL:${CLOCK_MMIO_READBACK}>:CONFIG_MMIO_READBACK>
)
