cmake_minimum_required(VERSION 3.20)
# Runs tools/check-disclosure on the real tree. Task 2 replaces this stub with the
# planted-shape mutation controls.
#   JW_SOURCE_DIR  repository root (required)
#   JW_MODE        check runs the real-tree scan (the only mode in this stub)
if(NOT DEFINED JW_SOURCE_DIR OR "${JW_SOURCE_DIR}" STREQUAL "")
  message(FATAL_ERROR "disclosure_scan: JW_SOURCE_DIR is required")
endif()

find_program(JW_SH sh REQUIRED)
execute_process(COMMAND "${JW_SH}" "${JW_SOURCE_DIR}/tools/check-disclosure" --root "${JW_SOURCE_DIR}"
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 30)
if(NOT result STREQUAL "0")
  message(FATAL_ERROR "disclosure_scan: real-tree scan exited ${result}: ${output}${errors}")
endif()
