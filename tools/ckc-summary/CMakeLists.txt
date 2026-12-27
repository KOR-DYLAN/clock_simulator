# SPDX-License-Identifier: BSD-3-Clause

add_executable(ckc-summary main.c summary_load.c summary_json.c)
target_link_libraries(ckc-summary PRIVATE ckc_app)

# Example configurations beside the program.
file(GLOB _examples CONFIGURE_DEPENDS examples/${CLOCK_TARGET_DIR}/*.json)
file(COPY ${_examples} DESTINATION ${CMAKE_CURRENT_BINARY_DIR})
