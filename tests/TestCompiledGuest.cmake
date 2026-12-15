cmake_minimum_required(VERSION 3.20)
# Checks on the recorded compiled C image. JW_MODE selects one:
#   headless  wrap, check identity and run jaggywar-headless to JCOK
#   api       wrap, check identity and compare guest RAM with the host compile
#   controls  require each wrong input to fail for its stated reason
#   digest    check an already wrapped JW_IMAGE (used by the controls)
set(needed_headless JW_WRAP_GUEST JW_CLI)
set(needed_api JW_WRAP_GUEST JW_CHECKER)
set(needed_controls JW_WRAP_GUEST JW_CHECKER)
set(needed_digest JW_IMAGE)
if(NOT DEFINED JW_MODE OR NOT DEFINED needed_${JW_MODE})
  message(FATAL_ERROR "Compiled guest test needs JW_MODE: headless, api, controls or digest")
endif()
foreach(required JW_SOURCE_DIR JW_TEST_DIR ${needed_${JW_MODE}})
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "Compiled guest test is missing ${required}")
  endif()
endforeach()
include("${JW_SOURCE_DIR}/fixtures/compiled/hello.cmake")
# A control may check an altered copy of the files; the pins stay in the tree.
if(NOT DEFINED JW_FIXTURE_DIR)
  set(JW_FIXTURE_DIR "${JW_SOURCE_DIR}/fixtures/compiled")
endif()
set(fixtures "${JW_FIXTURE_DIR}")

function(check_digest path bytes digest)
  file(SIZE "${path}" actual_bytes)
  file(SHA256 "${path}" actual_digest)
  if(NOT actual_bytes STREQUAL bytes OR NOT actual_digest STREQUAL digest)
    message(FATAL_ERROR "JW_GUEST_DIGEST_MISMATCH: ${path}: ${actual_bytes} bytes, ${actual_digest}")
  endif()
endfunction()

# Every mode but digest checks the recorded files before using them.
function(check_recorded_files)
  foreach(pair IN LISTS JW_COMPILED_RECORDED_FILES)
    if(NOT pair MATCHES "^([^|]+)[|]([0-9a-f]+)$")
      message(FATAL_ERROR "Malformed recorded file entry: ${pair}")
    endif()
    set(path "${fixtures}/${CMAKE_MATCH_1}")
    set(recorded "${CMAKE_MATCH_2}")
    set(actual "missing")
    if(EXISTS "${path}")
      file(SHA256 "${path}" actual)
    endif()
    if(NOT actual STREQUAL recorded)
      message(FATAL_ERROR "JW_GUEST_SOURCE_MISMATCH: ${path}: ${actual}")
    endif()
  endforeach()
  file(SHA256 "${fixtures}/hello.hex" hex_digest)
  if(NOT hex_digest STREQUAL JW_COMPILED_HEX_SHA256)
    message(FATAL_ERROR "JW_GUEST_DIGEST_MISMATCH: ${fixtures}/hello.hex: ${hex_digest}")
  endif()
endfunction()

function(wrap hex image)
  execute_process(COMMAND "${JW_WRAP_GUEST}" --emit-hex "${hex}" "${image}" "${image}.raw"
    --load ${JW_COMPILED_LOAD} --entry ${JW_COMPILED_ENTRY}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 5)
  if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Wrapper refused ${hex}: ${result}\n${output}${errors}")
  endif()
endfunction()

if(JW_MODE STREQUAL "digest")
  check_digest("${JW_IMAGE}" ${JW_COMPILED_ENVELOPE_BYTES} ${JW_COMPILED_ENVELOPE_SHA256})
  return()
endif()

file(REMOVE_RECURSE "${JW_TEST_DIR}")
file(MAKE_DIRECTORY "${JW_TEST_DIR}")
set(image "${JW_TEST_DIR}/hello.jgd")
check_recorded_files()
wrap("${fixtures}/hello.hex" "${image}")
# The rebuild script compares with these two pins; keep them true to hello.hex.
check_digest("${image}.raw" ${JW_COMPILED_RAW_BYTES} ${JW_COMPILED_RAW_SHA256})
check_digest("${image}" ${JW_COMPILED_ENVELOPE_BYTES} ${JW_COMPILED_ENVELOPE_SHA256})

if(JW_MODE STREQUAL "headless")
  execute_process(COMMAND "${JW_CLI}" run --profile 2 --content "${image}"
    --steps ${JW_COMPILED_STEP_BOUND} --pad0 0 --pad1 0
    --observe ${JW_COMPILED_RESULT_ADDRESS}:16 --expect ${JW_COMPILED_RESULT_HEX}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 20)
  if(NOT result STREQUAL "0" OR NOT output MATCHES "\"completed\":true" OR
     NOT output MATCHES "\"expectation_match\":true")
    message(FATAL_ERROR "Compiled guest run failed: ${result}\n${output}${errors}")
  endif()
  message(STATUS "${output}")
  # Control: a wrong run count must complete and then fail the expectation.
  string(REGEX REPLACE "1$" "2" wrong "${JW_COMPILED_RESULT_HEX}")
  execute_process(COMMAND "${JW_CLI}" run --profile 2 --content "${image}"
    --steps ${JW_COMPILED_STEP_BOUND} --pad0 0 --pad1 0
    --observe ${JW_COMPILED_RESULT_ADDRESS}:16 --expect ${wrong}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 5)
  if(wrong STREQUAL JW_COMPILED_RESULT_HEX OR NOT result STREQUAL "6" OR
     NOT output MATCHES "\"completed\":true" OR NOT output MATCHES "\"expectation_match\":false")
    message(FATAL_ERROR "Wrong expectation was not refused: ${result}\n${output}${errors}")
  endif()
  return()
endif()

if(JW_MODE STREQUAL "api")
  execute_process(COMMAND "${JW_CHECKER}" "${image}" ${JW_COMPILED_STEP_BOUND}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 40)
  if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Compiled guest check failed: ${result}\n${output}${errors}")
  endif()
  message(STATUS "${output}")
  return()
endif()

# A control passes only with both the exit status and the marker, so a fault, a
# load refusal or a crash cannot stand in for the intended failure.
function(require_failure name marker)
  execute_process(COMMAND ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 20)
  if(NOT result STREQUAL "1" OR NOT errors MATCHES "${marker}")
    message(FATAL_ERROR "Control ${name} did not fail with '${marker}': ${result}\n${output}${errors}")
  endif()
endfunction()

# Byte $00C3 is the low byte of an initial speed: $FE to $FD changes #163838 to
# #163837. The result block is checked first, so a balls failure also shows the
# altered program still returns 355149.
file(READ "${fixtures}/hello.hex" hex_text)
math(EXPR position "195 * 3")
string(SUBSTRING "${hex_text}" ${position} 2 original)
if(NOT original STREQUAL "fe")
  message(FATAL_ERROR "Altered-image control expects fe at offset 0x00C3, found ${original}")
endif()
string(SUBSTRING "${hex_text}" 0 ${position} before)
math(EXPR position "${position} + 2")
string(SUBSTRING "${hex_text}" ${position} -1 after)
file(WRITE "${JW_TEST_DIR}/altered.hex" "${before}fd${after}")
set(altered "${JW_TEST_DIR}/altered.jgd")
wrap("${JW_TEST_DIR}/altered.hex" "${altered}")
file(SHA256 "${altered}" altered_digest)
check_digest("${altered}" ${JW_COMPILED_ENVELOPE_BYTES} ${altered_digest})
require_failure(altered-image "JW_GUEST_SEMANTIC_MISMATCH: balls"
  "${JW_CHECKER}" "${altered}" ${JW_COMPILED_STEP_BOUND})
require_failure(recorded-digest "JW_GUEST_DIGEST_MISMATCH:"
  "${CMAKE_COMMAND}" -DJW_MODE=digest "-DJW_IMAGE=${altered}" "-DJW_SOURCE_DIR=${JW_SOURCE_DIR}"
  "-DJW_TEST_DIR=${JW_TEST_DIR}/digest" -P "${CMAKE_CURRENT_LIST_FILE}")
require_failure(wrong-expectation "JW_GUEST_SEMANTIC_MISMATCH: balls"
  "${JW_CHECKER}" "${image}" ${JW_COMPILED_STEP_BOUND} --expect-wrong)
require_failure(wrong-result "JW_GUEST_SEMANTIC_MISMATCH: result"
  "${JW_CHECKER}" "${image}" ${JW_COMPILED_STEP_BOUND} --expect-wrong-result)
require_failure(step-bound "JW_GUEST_SEMANTIC_MISMATCH: step bound"
  "${JW_CHECKER}" "${image}" 1000)

set(copy "${JW_TEST_DIR}/altered-source")
file(COPY "${fixtures}/" DESTINATION "${copy}")
file(APPEND "${copy}/jaguar-tools/examples/hello.c" "x")
require_failure(altered-source "JW_GUEST_SOURCE_MISMATCH:"
  "${CMAKE_COMMAND}" -DJW_MODE=api "-DJW_FIXTURE_DIR=${copy}" "-DJW_SOURCE_DIR=${JW_SOURCE_DIR}"
  "-DJW_WRAP_GUEST=${JW_WRAP_GUEST}" "-DJW_CHECKER=${JW_CHECKER}"
  "-DJW_TEST_DIR=${JW_TEST_DIR}/altered-source-run" -P "${CMAKE_CURRENT_LIST_FILE}")
