cmake_minimum_required(VERSION 3.20)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/VerificationRun.cmake")
# Runs the profile 4 exception guest through jaggywar-headless and compares the
# report with the same independent expectations the library checker holds.
execute_process(COMMAND "${JW_CLI}" run --profile 4 --content "${JW_IMAGE}" --steps 1000000 --pad0 0 --pad1 0
    --observe 12288:216
  RESULT_VARIABLE result OUTPUT_VARIABLE report ERROR_VARIABLE errors TIMEOUT 10)
jw_write_receipt("${JW_TEST_DIR}/headless.json" "${report}")
jw_write_receipt("${JW_TEST_DIR}/headless.stderr.txt" "${errors}")
if(NOT result STREQUAL "0")
  message(FATAL_ERROR "Exception guest headless run failed: ${result}; ${errors}")
endif()

function(check_report path expected marker)
  execute_process(COMMAND "${JW_CHECKER}" "${JW_IMAGE}" --headless "${path}"
    RESULT_VARIABLE result ERROR_VARIABLE errors TIMEOUT 10)
  if(NOT result STREQUAL "${expected}" OR (NOT "${marker}" STREQUAL "" AND NOT errors MATCHES "${marker}"))
    message(FATAL_ERROR "Exception guest headless check of ${path}: exit=${result}, wanted=${expected}; ${errors}")
  endif()
endfunction()
check_report("${JW_TEST_DIR}/headless.json" 0 "")

# Negative control on the raw text: the first logged word 0x21 (vector 33) becomes 0x22.
string(REPLACE [["observed":"00000021]] [["observed":"00000022]] corrupted "${report}")
if(corrupted STREQUAL report)
  message(FATAL_ERROR "The corrupted exception guest report control did not change the report")
endif()
jw_write_receipt("${JW_TEST_DIR}/headless-corrupted.json" "${corrupted}")
check_report("${JW_TEST_DIR}/headless-corrupted.json" 1 "JW_GUEST_SEMANTIC_MISMATCH: headless log word 0")

string(REGEX REPLACE [["observed":"[0-9a-f]+"]] [["observed":"0"]] shortened "${report}")
if(shortened STREQUAL report)
  message(FATAL_ERROR "The shortened exception guest report control did not change the report")
endif()
jw_write_receipt("${JW_TEST_DIR}/headless-shortened.json" "${shortened}")
check_report("${JW_TEST_DIR}/headless-shortened.json" 1 "JW_GUEST_SEMANTIC_MISMATCH: headless observed length differs")
