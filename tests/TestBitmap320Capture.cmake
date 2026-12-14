cmake_minimum_required(VERSION 3.20)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/VerificationRun.cmake")
execute_process(COMMAND "${JW_CLI}" capture --profile 3 --content "${JW_IMAGE}" --steps 1000000 --pad0 0 --pad1 0
  RESULT_VARIABLE result OUTPUT_VARIABLE report ERROR_VARIABLE errors TIMEOUT 10)
jw_write_receipt("${JW_TEST_DIR}/headless.json" "${report}")
jw_write_receipt("${JW_TEST_DIR}/headless.stderr.txt" "${errors}")
if(NOT result STREQUAL "0")
  message(FATAL_ERROR "320x240 headless capture failed: ${result}; ${errors}")
endif()
foreach(row "status|ok" "stop_reason|output" "bounded_capture|ON" "video_valid|ON" "audio_valid|OFF"
    "video_format|1" "video_width|320" "video_height|240" "video_stride|320" "video_field_index|0"
    "video_interlaced|OFF" "actual_steps|230953")
  string(REPLACE "|" ";" parts "${row}")
  list(GET parts 0 key)
  list(GET parts 1 wanted)
  string(JSON value ERROR_VARIABLE error GET "${report}" "${key}")
  if(error OR NOT "${value}" STREQUAL "${wanted}")
    message(FATAL_ERROR "320x240 headless descriptor mismatch: ${key}=${value}, wanted=${wanted}; ${error}")
  endif()
endforeach()
string(JSON pixels ERROR_VARIABLE error LENGTH "${report}" pixels)
if(error OR NOT pixels EQUAL 76800)
  message(FATAL_ERROR "320x240 headless field is incomplete: ${pixels}; ${error}")
endif()

function(check_report path expected marker)
  execute_process(COMMAND "${JW_CHECKER}" "${JW_IMAGE}" --headless "${path}"
    RESULT_VARIABLE result ERROR_VARIABLE errors TIMEOUT 10)
  if(NOT result STREQUAL "${expected}" OR (NOT "${marker}" STREQUAL "" AND NOT errors MATCHES "${marker}"))
    message(FATAL_ERROR "320x240 pixel check of ${path}: exit=${result}, wanted=${expected}; ${errors}")
  endif()
endfunction()
check_report("${JW_TEST_DIR}/headless.json" 0 "")

# Negative control on the raw text: change only the last pixel. The closing
# bracket anchors it, because the same value also occurs earlier in the array.
string(REPLACE [[,8421440],"audio_format"]] [[,8421441],"audio_format"]] corrupted "${report}")
if(corrupted STREQUAL report)
  message(FATAL_ERROR "The corrupted 320x240 report control did not change the report")
endif()
jw_write_receipt("${JW_TEST_DIR}/headless-corrupted.json" "${corrupted}")
check_report("${JW_TEST_DIR}/headless-corrupted.json" 1 "JW_GUEST_SEMANTIC_MISMATCH: headless pixel differs")
