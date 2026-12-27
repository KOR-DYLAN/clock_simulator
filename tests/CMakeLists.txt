# SPDX-License-Identifier: BSD-3-Clause

add_executable(test_ckc ${CLOCK_TARGET_DIR}/test_ckc.c)
target_include_directories(test_ckc PRIVATE . $<TARGET_PROPERTY:ckc,INCLUDE_DIRECTORIES>)
target_link_libraries(test_ckc PRIVATE ckc)
add_test(NAME ckc COMMAND test_ckc)

# Waits that time out, through the hook of the simulated registers.
add_executable(test_ckc_timeout ${CLOCK_TARGET_DIR}/test_ckc_timeout.c)
target_include_directories(test_ckc_timeout PRIVATE . $<TARGET_PROPERTY:ckc,INCLUDE_DIRECTORIES>)
target_link_libraries(test_ckc_timeout PRIVATE ckc)
add_test(NAME ckc_timeout COMMAND test_ckc_timeout)

# The wait of the board build, which is not in the simulated driver.
set(_ckc_dir ${PROJECT_SOURCE_DIR}/drivers/ckc)
add_executable(test_ckc_poll
    test_ckc_poll.c
    ${_ckc_dir}/common/mmio/ckc_mmio.c
    ${_ckc_dir}/${CLOCK_TARGET_DIR}/mmio/ckc_target_mmio.c
)
target_include_directories(test_ckc_poll PRIVATE . $<TARGET_PROPERTY:ckc,INCLUDE_DIRECTORIES>)
add_test(NAME ckc_poll COMMAND test_ckc_poll)

# The samples of the chip are checked against the registers, so the test needs the driver headers.
add_executable(test_rst test_rst.c)
target_include_directories(test_rst PRIVATE
    . ${CLOCK_TARGET_DIR} $<TARGET_PROPERTY:rst,INCLUDE_DIRECTORIES>
)
target_link_libraries(test_rst PRIVATE rst)
add_test(NAME rst COMMAND test_rst)

# The tool API, for a chip that has a test of its clock setup.
if(CLOCK_TOOLS AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${CLOCK_TARGET_DIR}/test_ckc_tool.c)
    add_executable(test_ckc_tool ${CLOCK_TARGET_DIR}/test_ckc_tool.c)
    target_include_directories(test_ckc_tool PRIVATE .)
    target_link_libraries(test_ckc_tool PRIVATE ckc_tool)
    add_test(NAME ckc_tool COMMAND test_ckc_tool)
endif()
