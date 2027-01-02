# SPDX-License-Identifier: BSD-3-Clause

# test_find(<variable> <file>): a test of the chip, else the one of model/, else nothing
set(_target_dirs ${CLOCK_TARGET_DIR})
if(CLOCK_MODELS)
    list(APPEND _target_dirs model)
endif()
function(test_find out file)
    set(_found)
    foreach(_dir ${_target_dirs})
        if(NOT _found AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${_dir}/${file})
            set(_found ${_dir}/${file})
        endif()
    endforeach()
    set(${out} ${_found} PARENT_SCOPE)
endfunction()

test_find(_source test_ckc.c)
add_executable(test_ckc ${_source})
target_include_directories(test_ckc PRIVATE . ${_target_dirs} $<TARGET_PROPERTY:ckc,INCLUDE_DIRECTORIES>)
target_link_libraries(test_ckc PRIVATE ckc)
add_test(NAME ckc COMMAND test_ckc)

# Even divisors only, at every clock.
add_executable(test_ckc_duty test_ckc_duty.c)
target_include_directories(test_ckc_duty PRIVATE . $<TARGET_PROPERTY:ckc,INCLUDE_DIRECTORIES>)
target_link_libraries(test_ckc_duty PRIVATE ckc)
add_test(NAME ckc_duty COMMAND test_ckc_duty)

# The trace tells of every register before the access. The test looks at each of them.
if(CLOCK_TRACE)
    add_executable(test_ckc_trace test_ckc_trace.c)
    target_include_directories(test_ckc_trace PRIVATE . $<TARGET_PROPERTY:ckc,INCLUDE_DIRECTORIES>)
    target_link_libraries(test_ckc_trace PRIVATE ckc)
    target_compile_definitions(test_ckc_trace PRIVATE
        $<$<BOOL:${CLOCK_MMIO_READBACK}>:CONFIG_MMIO_READBACK>
    )
    target_link_options(test_ckc_trace PRIVATE
        -Wl,--wrap=ckc_mmio_bus_read32 -Wl,--wrap=ckc_mmio_bus_write32
    )
    add_test(NAME ckc_trace COMMAND test_ckc_trace)
endif()

# Waits that time out, through the hook of the simulated registers.
test_find(_source test_ckc_timeout.c)
add_executable(test_ckc_timeout ${_source})
target_include_directories(test_ckc_timeout PRIVATE . ${_target_dirs} $<TARGET_PROPERTY:ckc,INCLUDE_DIRECTORIES>)
target_link_libraries(test_ckc_timeout PRIVATE ckc)
add_test(NAME ckc_timeout COMMAND test_ckc_timeout)

# The wait of the board build, which is not in the simulated driver.
set(_mmio_dirs ${CLOCK_TARGET_DIR} common)
list(TRANSFORM _mmio_dirs PREPEND ${PROJECT_SOURCE_DIR}/drivers/ckc/)
list(TRANSFORM _mmio_dirs APPEND /mmio)
clock_glob_sources(_sources ${_mmio_dirs})
list(FILTER _sources INCLUDE REGEX "/ckc(_target)?_mmio\\.c$")
add_executable(test_ckc_poll test_ckc_poll.c ${_sources})
target_include_directories(test_ckc_poll PRIVATE . $<TARGET_PROPERTY:ckc,INCLUDE_DIRECTORIES>)
add_test(NAME ckc_poll COMMAND test_ckc_poll)

# The samples of the chip are checked against the registers, so the test needs the driver headers.
add_executable(test_rst test_rst.c)
target_include_directories(test_rst PRIVATE
    . ${_target_dirs} $<TARGET_PROPERTY:ckc,INCLUDE_DIRECTORIES>
)
target_link_libraries(test_rst PRIVATE ckc)
add_test(NAME rst COMMAND test_rst)

# Start and stop of whole modules, for a chip that has them. The test looks at every register write.
test_find(_source test_rst_module.c)
if(_source)
    add_executable(test_rst_module ${_source})
    target_include_directories(test_rst_module PRIVATE
        . ${_target_dirs} $<TARGET_PROPERTY:ckc,INCLUDE_DIRECTORIES>
    )
    target_link_libraries(test_rst_module PRIVATE ckc)
    target_link_options(test_rst_module PRIVATE -Wl,--wrap=ckc_mmio_bus_write32)
    add_test(NAME rst_module COMMAND test_rst_module)
endif()

# Order of the steps that stop and start a whole sub-system, for a chip with such sequences.
test_find(_source test_rst_subsys.c)
test_find(_steps test_rst_steps.h)
if(_source AND _steps)
    add_executable(test_rst_subsys ${_source})
    target_include_directories(test_rst_subsys PRIVATE
        . ${_target_dirs} $<TARGET_PROPERTY:ckc,INCLUDE_DIRECTORIES>
    )
    target_link_libraries(test_rst_subsys PRIVATE ckc)
    target_link_options(test_rst_subsys PRIVATE -Wl,--wrap=ckc_mmio_bus_write32)
    add_test(NAME rst_subsys COMMAND test_rst_subsys)
endif()

# Automatic clock gating and clock monitors on a chip without them, and with a wrong id.
add_executable(test_ckc_optional test_ckc_optional.c)
target_include_directories(test_ckc_optional PRIVATE .)
target_link_libraries(test_ckc_optional PRIVATE ckc)
add_test(NAME ckc_optional COMMAND test_ckc_optional)

# Automatic clock gating, for a chip that has it.
test_find(_source test_ckc_auto_gate.c)
test_find(_samples test_ckc_qch_samples.h)
if(_source AND _samples)
    add_executable(test_ckc_auto_gate ${_source})
    target_include_directories(test_ckc_auto_gate PRIVATE
        . ${_target_dirs} $<TARGET_PROPERTY:ckc,INCLUDE_DIRECTORIES>
    )
    target_link_libraries(test_ckc_auto_gate PRIVATE ckc)
    add_test(NAME ckc_auto_gate COMMAND test_ckc_auto_gate)
endif()

# Register blocks with a protection. The test looks at every register write.
test_find(_source test_ckc_access.c)
if(_source AND EXISTS ${PROJECT_SOURCE_DIR}/host/${CLOCK_TARGET_DIR}/ckc_sim_accessregs.c)
    add_executable(test_ckc_access ${_source})
    target_include_directories(test_ckc_access PRIVATE
        . ${_target_dirs} $<TARGET_PROPERTY:ckc,INCLUDE_DIRECTORIES>
    )
    target_link_libraries(test_ckc_access PRIVATE ckc)
    target_link_options(test_ckc_access PRIVATE -Wl,--wrap=ckc_mmio_bus_write32)
    add_test(NAME ckc_access COMMAND test_ckc_access)
endif()

# Clock monitors, for a chip that has them.
test_find(_source test_ckc_monitor.c)
test_find(_samples test_ckc_monitor_samples.h)
if(_source AND _samples)
    add_executable(test_ckc_monitor ${_source})
    target_include_directories(test_ckc_monitor PRIVATE
        . ${_target_dirs} $<TARGET_PROPERTY:ckc,INCLUDE_DIRECTORIES>
    )
    target_link_libraries(test_ckc_monitor PRIVATE ckc)
    add_test(NAME ckc_monitor COMMAND test_ckc_monitor)
endif()

# The tool API, for a chip that has a test of its clock setup.
test_find(_source test_ckc_tool.c)
if(CLOCK_TOOLS AND _source)
    add_executable(test_ckc_tool ${_source})
    target_include_directories(test_ckc_tool PRIVATE . ${_target_dirs})
    target_link_libraries(test_ckc_tool PRIVATE ckc_tool)
    add_test(NAME ckc_tool COMMAND test_ckc_tool)
endif()

# The shared library, built into the test: what it tells about a node is what the node takes.
if(CLOCK_TOOLS)
    add_executable(test_clk_sim
        test_clk_sim.c
        ${PROJECT_SOURCE_DIR}/clk_sim/clk_sim.c
        ${PROJECT_SOURCE_DIR}/clk_sim/clk_sim_lock.c
    )
    target_include_directories(test_clk_sim PRIVATE
        . ${PROJECT_SOURCE_DIR}/clk_sim/include ${PROJECT_SOURCE_DIR}/host
        $<TARGET_PROPERTY:ckc,INCLUDE_DIRECTORIES>
    )
    target_compile_definitions(test_clk_sim PRIVATE
        CLK_SIM_TARGET_NAME=${CLOCK_TARGET}
        CLK_SIM_ENTRY_NAME=clk_sim_test_get_api
    )
    target_link_libraries(test_clk_sim PRIVATE ckc_tool)
    if(NOT WIN32)
        find_package(Threads REQUIRED)
        target_link_libraries(test_clk_sim PRIVATE Threads::Threads)
    endif()
    add_test(NAME clk_sim COMMAND test_clk_sim)
endif()

# What ckc-summary makes of its input files; the same for every chip.
if(CLOCK_TOOLS)
    add_executable(test_summary_json
        test_summary_json.c
        ${PROJECT_SOURCE_DIR}/tools/ckc-summary/summary_json.c
    )
    target_include_directories(test_summary_json PRIVATE
        . ${PROJECT_SOURCE_DIR}/tools/ckc-summary
    )
    target_link_libraries(test_summary_json PRIVATE ckc_app)
    add_test(NAME summary_json COMMAND test_summary_json)
endif()
