cmake_minimum_required(VERSION 3.20)
# Instruction inventory of the recorded compiled image. Wrap fixtures/compiled/
# hello.hex, confirm the flat image is the recorded one, then require every
# instruction to match the pair table shared with test_cpu_pairs. Each negative
# control must fail with its own exit status and marker.
foreach(required JW_WRAP_GUEST JW_CHECKER JW_SOURCE_DIR JW_TEST_DIR)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "Compiled image test is missing ${required}")
  endif()
endforeach()
include("${JW_SOURCE_DIR}/fixtures/compiled/hello.cmake")
set(fixtures "${JW_SOURCE_DIR}/fixtures/compiled")

function(wrap hex image)
  execute_process(COMMAND "${JW_WRAP_GUEST}" --emit-hex "${hex}" "${image}" "${image}.raw"
    --load ${JW_COMPILED_LOAD} --entry ${JW_COMPILED_ENTRY}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 5)
  if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Wrapper refused ${hex}: ${result}\n${output}${errors}")
  endif()
endfunction()

# A control passes only with both the exit status and the stderr marker.
set(controls 0)
function(require_failure name status marker)
  execute_process(COMMAND ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 20)
  if(NOT result STREQUAL "${status}" OR NOT errors MATCHES "${marker}")
    message(FATAL_ERROR "Control ${name} did not exit ${status} with '${marker}': ${result}\n${output}${errors}")
  endif()
  math(EXPR count "${controls} + 1")
  set(controls ${count} PARENT_SCOPE)
endfunction()

# Replace the byte at a hex file offset after checking what it held.
function(alter_byte name offset original replacement)
  file(READ "${fixtures}/hello.hex" hex_text)
  math(EXPR position "${offset} * 3")
  string(SUBSTRING "${hex_text}" ${position} 2 held)
  if(NOT held STREQUAL "${original}")
    message(FATAL_ERROR "Control ${name} expects ${original} at offset ${offset}, found ${held}")
  endif()
  string(SUBSTRING "${hex_text}" 0 ${position} before)
  math(EXPR position "${position} + 2")
  string(SUBSTRING "${hex_text}" ${position} -1 after)
  file(MAKE_DIRECTORY "${JW_TEST_DIR}/${name}")
  file(WRITE "${JW_TEST_DIR}/${name}/altered.hex" "${before}${replacement}${after}")
  wrap("${JW_TEST_DIR}/${name}/altered.hex" "${JW_TEST_DIR}/${name}/altered.jgd")
endfunction()

file(REMOVE_RECURSE "${JW_TEST_DIR}")
file(MAKE_DIRECTORY "${JW_TEST_DIR}")
set(image "${JW_TEST_DIR}/hello.jgd")
wrap("${fixtures}/hello.hex" "${image}")
set(raw "${image}.raw")
file(SIZE "${raw}" raw_bytes)
file(SHA256 "${raw}" raw_digest)
if(NOT raw_bytes STREQUAL JW_COMPILED_RAW_BYTES OR NOT raw_digest STREQUAL JW_COMPILED_RAW_SHA256)
  message(FATAL_ERROR "JW_GUEST_DIGEST_MISMATCH: ${raw}: ${raw_bytes} bytes, ${raw_digest}")
endif()
set(check "${JW_CHECKER}" "${raw}" ${JW_COMPILED_LOAD} ${JW_COMPILED_ENTRY} ${JW_COMPILED_RESULT_ADDRESS})

execute_process(COMMAND ${check}
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 20)
if(NOT result STREQUAL "0" OR NOT output MATCHES "251 instructions" OR NOT output MATCHES "85 of 85 pairs")
  message(FATAL_ERROR "Compiled image inventory failed: ${result}\n${output}${errors}")
endif()
string(STRIP "${output}" output)
message(STATUS "${output}")

require_failure(drop-early-pair 1 "JW_IMAGE_PAIR_MISSING" ${check} --drop-pair "movel Dn,-(An)")
require_failure(drop-late-pair 1 "JW_IMAGE_PAIR_MISSING" ${check} --drop-pair "stop #imm")
require_failure(wrong-count 1 "JW_IMAGE_COUNT" ${check} --expect-wrong)
require_failure(unknown-pair 2 "usage" ${check} --drop-pair "no such pair")

# The altered images are wrapped again, so the checker reads what the wrapper writes.
alter_byte(opcode 1 e7 a7)
require_failure(altered-opcode 1 "JW_IMAGE_PAIR_MISSING: [^\n]*00004000"
  "${JW_CHECKER}" "${JW_TEST_DIR}/opcode/altered.jgd.raw" ${JW_COMPILED_LOAD} ${JW_COMPILED_ENTRY} ${JW_COMPILED_RESULT_ADDRESS})
alter_byte(trailing 1000 00 01)
require_failure(trailing-data 1 "JW_IMAGE_DATA_AFTER_CODE"
  "${JW_CHECKER}" "${JW_TEST_DIR}/trailing/altered.jgd.raw" ${JW_COMPILED_LOAD} ${JW_COMPILED_ENTRY} ${JW_COMPILED_RESULT_ADDRESS})
alter_byte(header 312 4a 4b)
require_failure(corrupt-header 1 "JW_IMAGE_HEADER"
  "${JW_CHECKER}" "${JW_TEST_DIR}/header/altered.jgd.raw" ${JW_COMPILED_LOAD} ${JW_COMPILED_ENTRY} ${JW_COMPILED_RESULT_ADDRESS})
message(STATUS "${controls} controls run")
