# SPDX-License-Identifier: BSD-3-Clause
#
# The board needs include/ and drivers/ only. The driver has three parts:
#
#   <chip>/   the tables of the chip, and control code that no other chip could use
#   model/    modules, one directory for each kind of hardware, that the chip picks in its file models
#   common/   what does not depend on the hardware: the API, the search of the clock tree, and the
#             access to registers and tables
#
# A file takes the place of the file with the same name in a later part. Files of the clock API start
# with ckc_, those of the reset API with rst_; the registers below them are shared.

set(_include_dirs ${CMAKE_CURRENT_SOURCE_DIR}/ckc/${CLOCK_TARGET_DIR}/include)
set(_dirs)
file(GLOB_RECURSE _chip_dirs CONFIGURE_DEPENDS LIST_DIRECTORIES true
    ${CMAKE_CURRENT_SOURCE_DIR}/ckc/${CLOCK_TARGET_DIR}/*
)
foreach(_dir ${_chip_dirs})
    if(IS_DIRECTORY ${_dir} AND NOT _dir IN_LIST _include_dirs)
        list(APPEND _dirs ${_dir})
    endif()
endforeach()
foreach(_model ${CLOCK_MODELS})
    set(_dir ${CMAKE_CURRENT_SOURCE_DIR}/ckc/model/${_model})
    if(NOT IS_DIRECTORY ${_dir})
        message(FATAL_ERROR "${CLOCK_TARGET_DIR}/models: there is no model '${_model}'")
    endif()
    list(APPEND _dirs ${_dir})
endforeach()
if(CLOCK_MODELS)
    list(APPEND _include_dirs ${CMAKE_CURRENT_SOURCE_DIR}/ckc/model/include)
endif()
list(APPEND _include_dirs ${CMAKE_CURRENT_SOURCE_DIR}/ckc/common/include)
foreach(_topic core composite node mmio trace)
    list(APPEND _dirs ${CMAKE_CURRENT_SOURCE_DIR}/ckc/common/${_topic})
endforeach()

clock_glob_sources(_sources ${_dirs})
if(CLOCK_SIMULATION)
    # host/ adds ckc_sim_mmio.c, which keeps the registers in RAM.
    list(FILTER _sources EXCLUDE REGEX "/ckc(_target)?_mmio\\.c$")
endif()

add_library(ckc STATIC ${_sources})
target_include_directories(ckc
    PUBLIC ${PROJECT_SOURCE_DIR}/include ${_include_dirs}
    PRIVATE ${_dirs}
)
target_compile_definitions(ckc
    PUBLIC
        $<$<BOOL:${CLOCK_NODE_NAMES}>:CONFIG_NODE_NAMES>
        $<$<BOOL:${CLOCK_SIMULATION}>:CONFIG_MMIO_ACCESSORS>
        $<$<BOOL:${CLOCK_TRACE}>:CONFIG_TRACE>
    PRIVATE
        $<$<BOOL:${CLOCK_MMIO_READBACK}>:CONFIG_MMIO_READBACK>
        $<$<BOOL:${CLOCK_SIMULATION}>:CONFIG_TRACE_ADDR=ckc_sim_get_bus_addr>
)
