cmake_minimum_required(VERSION 3.20)
# Wrap the recorded compiled C image, check its identity and run it headless.
foreach(required JW_WRAP_GUEST JW_CLI JW_SOURCE_DIR JW_TEST_DIR)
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

function(check_digest path bytes digest)
  file(SIZE "${path}" actual_bytes)
  file(SHA256 "${path}" actual_digest)
  if(NOT actual_bytes STREQUAL bytes OR NOT actual_digest STREQUAL digest)
    message(FATAL_ERROR "JW_GUEST_DIGEST_MISMATCH: ${path}: ${actual_bytes} bytes, ${actual_digest}")
  endif()
endfunction()

file(REMOVE_RECURSE "${JW_TEST_DIR}")
file(MAKE_DIRECTORY "${JW_TEST_DIR}")
set(hex "${fixtures}/hello.hex")
set(image "${JW_TEST_DIR}/hello.jgd")
file(SHA256 "${hex}" hex_digest)
if(NOT hex_digest STREQUAL JW_COMPILED_HEX_SHA256)
  message(FATAL_ERROR "JW_GUEST_DIGEST_MISMATCH: ${hex}: ${hex_digest}")
endif()
execute_process(COMMAND "${JW_WRAP_GUEST}" --emit-hex "${hex}" "${image}"
  --load ${JW_COMPILED_LOAD} --entry ${JW_COMPILED_ENTRY}
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 5)
if(NOT result STREQUAL "0")
  message(FATAL_ERROR "Wrapper refused the recorded image: ${result}\n${output}${errors}")
endif()
check_digest("${image}" ${JW_COMPILED_ENVELOPE_BYTES} ${JW_COMPILED_ENVELOPE_SHA256})

execute_process(COMMAND "${JW_CLI}" run --profile 2 --content "${image}"
  --steps ${JW_COMPILED_STEP_BOUND} --pad0 0 --pad1 0
  --observe ${JW_COMPILED_RESULT_ADDRESS}:16 --expect ${JW_COMPILED_RESULT_HEX}
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 20)
if(NOT result STREQUAL "0" OR NOT output MATCHES "\"completed\":true" OR
   NOT output MATCHES "\"expectation_match\":true")
  message(FATAL_ERROR "Compiled guest run failed: ${result}\n${output}${errors}")
endif()
message(STATUS "${output}")
