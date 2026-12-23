cmake_minimum_required(VERSION 3.20)
# Runs tools/check-disclosure on the real tree and on planted scratch copies.
#   JW_SOURCE_DIR  repository root (required)
#   JW_TEST_DIR    fresh scratch directory (required unless JW_MODE is check)
#   JW_MODE        check runs only the real-tree scan; otherwise the scan runs on
#                  the source tree and every control runs
# Every control that expects a failure requires exit 1 and the DISCLOSURE: marker
# with the named shape.
if(NOT DEFINED JW_SOURCE_DIR OR "${JW_SOURCE_DIR}" STREQUAL "")
  message(FATAL_ERROR "disclosure_scan: JW_SOURCE_DIR is required")
endif()
if(NOT DEFINED JW_MODE)
  set(JW_MODE "full")
endif()
if(NOT JW_MODE STREQUAL "check" AND (NOT DEFINED JW_TEST_DIR OR "${JW_TEST_DIR}" STREQUAL ""))
  message(FATAL_ERROR "disclosure_scan: JW_TEST_DIR is required")
endif()

find_program(JW_SH sh REQUIRED)
set(baseline "${JW_SOURCE_DIR}/tools/disclosure-baseline.txt")

# Run the scan and require the expected exit code. A non-empty reason also
# requires the DISCLOSURE: marker and that text on stderr.
function(run_scan root expected reason)
  execute_process(COMMAND "${JW_SH}" "${JW_SOURCE_DIR}/tools/check-disclosure"
      --root "${root}" --baseline "${baseline}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 30)
  if(NOT result STREQUAL "${expected}")
    message(FATAL_ERROR "disclosure_scan: scan of ${root} exited ${result}, expected ${expected}: ${output}${errors}")
  endif()
  if(NOT reason STREQUAL "")
    string(REGEX REPLACE "[ \n\t]+" " " errors "${errors}")
    string(FIND "${errors}" "DISCLOSURE:" marker)
    string(FIND "${errors}" "${reason}" found)
    if(marker EQUAL -1 OR found EQUAL -1)
      message(FATAL_ERROR "disclosure_scan: scan of ${root} failed without '${reason}': ${errors}")
    endif()
  endif()
endfunction()

if(JW_MODE STREQUAL "check")
  run_scan("${JW_SOURCE_DIR}" 0 "")
  return()
endif()

# Run the scan with an explicit baseline and require the expected exit code.
function(run_scan_baseline root baseline_path expected reason)
  execute_process(COMMAND "${JW_SH}" "${JW_SOURCE_DIR}/tools/check-disclosure"
      --root "${root}" --baseline "${baseline_path}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 30)
  if(NOT result STREQUAL "${expected}")
    message(FATAL_ERROR "disclosure_scan: scan of ${root} exited ${result}, expected ${expected}: ${output}${errors}")
  endif()
  if(NOT reason STREQUAL "")
    string(REGEX REPLACE "[ \n\t]+" " " errors "${errors}")
    string(FIND "${errors}" "DISCLOSURE:" marker)
    string(FIND "${errors}" "${reason}" found)
    if(marker EQUAL -1 OR found EQUAL -1)
      message(FATAL_ERROR "disclosure_scan: scan of ${root} failed without '${reason}': ${errors}")
    endif()
  endif()
endfunction()

run_scan("${JW_SOURCE_DIR}" 0 "")

# Copy the bounded file sets into a scratch root, preserving relative paths.
function(stage_tree name out)
  set(root "${JW_TEST_DIR}/disclosure-scan/${name}")
  file(REMOVE_RECURSE "${root}")
  file(MAKE_DIRECTORY "${root}/include" "${root}/.github")
  file(COPY "${JW_SOURCE_DIR}/README.md" DESTINATION "${root}")
  file(COPY "${JW_SOURCE_DIR}/docs" DESTINATION "${root}")
  file(COPY "${JW_SOURCE_DIR}/include/jaggywar" DESTINATION "${root}/include")
  file(COPY "${JW_SOURCE_DIR}/.github/workflows" DESTINATION "${root}/.github")
  set(${out} "${root}" PARENT_SCOPE)
endfunction()

set(control_count 0)

# Replace one string in a copied file and require the scan to fail with the
# named shape. A replacement that changes nothing fails here.
function(control name file find replace reason)
  stage_tree("${name}" root)
  file(READ "${root}/${file}" before)
  string(REPLACE "${find}" "${replace}" after "${before}")
  if(after STREQUAL before)
    message(FATAL_ERROR "disclosure_scan: control ${name} did not change ${file}")
  endif()
  file(WRITE "${root}/${file}" "${after}")
  run_scan("${root}" 1 "${reason}")
  math(EXPR count "${control_count} + 1")
  set(control_count ${count} PARENT_SCOPE)
endfunction()

# The unmutated copy is clean.
stage_tree(clean root)
run_scan("${root}" 0 "")
math(EXPR control_count "${control_count} + 1")

# A new address, opcode and digest are each detected. The header digest uses the
# same 64-hex value as the covered_digest control below, so the contrast is the
# key, not the value.
control(address docs/supported.md
  "# What Jaggywar supports" "# What Jaggywar supports 0x00ABCDEF"
  "DISCLOSURE: new address")
control(opcode .github/workflows/verify.yml
  "name: Required portable core guest and gameplay verification"
  "name: Required portable core guest and gameplay verification 0xDEAD"
  "DISCLOSURE: new opcode")
# A $ device-address form glued to a preceding hex digit is still caught: the
# normalizer inserts a space so the downstream non-hex guard sees a boundary.
control(glued-address docs/supported.md
  "# What Jaggywar supports" "# What Jaggywar supportsa$00ABCDEF"
  "DISCLOSURE: new address")
control(digest include/jaggywar/jaggywar.h
  "#define JW_API_VERSION UINT32_C(3)"
  "#define JW_API_VERSION UINT32_C(3)\n/* 0000000000000000000000000000000000000000000000000000000000000000 */"
  "DISCLOSURE: new digest")

# The address shape is anchored: the planted address yields exactly one address
# token and no opcode token, so its first four digits are not double-counted.
stage_tree(address-shape root)
file(READ "${root}/docs/supported.md" before)
string(REPLACE "# What Jaggywar supports" "# What Jaggywar supports 0x00ABCDEF" after "${before}")
if(after STREQUAL before)
  message(FATAL_ERROR "disclosure_scan: address-shape control did not change docs/supported.md")
endif()
file(WRITE "${root}/docs/supported.md" "${after}")
set(shape_baseline "${JW_TEST_DIR}/disclosure-scan/address-shape-baseline.txt")
execute_process(COMMAND "${JW_SH}" "${JW_SOURCE_DIR}/tools/check-disclosure"
    --root "${root}" --baseline "${shape_baseline}" --write-baseline
  RESULT_VARIABLE shape_result OUTPUT_QUIET ERROR_VARIABLE shape_errors TIMEOUT 30)
if(NOT shape_result STREQUAL "0")
  message(FATAL_ERROR "disclosure_scan: address-shape baseline write exited ${shape_result}: ${shape_errors}")
endif()
file(STRINGS "${shape_baseline}" shape_lines)
set(address_hits 0)
set(opcode_hits 0)
foreach(line IN LISTS shape_lines)
  if(line STREQUAL "address\t0x00abcdef")
    math(EXPR address_hits "${address_hits} + 1")
  endif()
  string(FIND "${line}" "opcode\t0x00ab" opcode_at)
  if(opcode_at EQUAL 0)
    math(EXPR opcode_hits "${opcode_hits} + 1")
  endif()
endforeach()
if(NOT address_hits EQUAL 1)
  message(FATAL_ERROR "disclosure_scan: planted address yielded ${address_hits} address tokens, expected 1")
endif()
if(NOT opcode_hits EQUAL 0)
  message(FATAL_ERROR "disclosure_scan: planted address yielded ${opcode_hits} opcode tokens, expected 0")
endif()
math(EXPR control_count "${control_count} + 1")

# A covered_digest line is exempt: the same digest under that key passes, while
# the digest control above proves the bare value fails.
stage_tree(covered-digest root)
file(READ "${root}/docs/supported.md" before)
string(REPLACE "# What Jaggywar supports"
  "# What Jaggywar supports\n\ncovered_digest: 0000000000000000000000000000000000000000000000000000000000000000"
  after "${before}")
if(after STREQUAL before)
  message(FATAL_ERROR "disclosure_scan: covered-digest control did not change docs/supported.md")
endif()
file(WRITE "${root}/docs/supported.md" "${after}")
run_scan("${root}" 0 "")
math(EXPR control_count "${control_count} + 1")

# The exemption drops only the key and its value: an address appended to the
# covered_digest line is still scanned and fails.
stage_tree(covered-digest-token root)
file(READ "${root}/docs/supported.md" before)
string(REPLACE "# What Jaggywar supports"
  "# What Jaggywar supports\n\ncovered_digest: 0000000000000000000000000000000000000000000000000000000000000000 0x00ABCDEF"
  after "${before}")
if(after STREQUAL before)
  message(FATAL_ERROR "disclosure_scan: covered-digest-token control did not change docs/supported.md")
endif()
file(WRITE "${root}/docs/supported.md" "${after}")
run_scan("${root}" 1 "DISCLOSURE: new address")
math(EXPR control_count "${control_count} + 1")

# The project's $<hex> assembler form and an uppercase 0X prefix are normalized
# and detected, so a new device address in either spelling fails.
control(dollar-address docs/supported.md
  "# What Jaggywar supports" "# What Jaggywar supports $00ABCDEF"
  "DISCLOSURE: new address")
control(uppercase-address docs/supported.md
  "# What Jaggywar supports" "# What Jaggywar supports 0X00ABCDEF"
  "DISCLOSURE: new address")

# A root with no scanned file fails closed instead of reporting clean.
set(empty_root "${JW_TEST_DIR}/disclosure-scan/empty-root")
file(REMOVE_RECURSE "${empty_root}")
file(MAKE_DIRECTORY "${empty_root}")
run_scan("${empty_root}" 2 "no files scanned")
math(EXPR control_count "${control_count} + 1")

# A missing baseline is an input problem, not a clean scan.
set(missing_baseline "${JW_TEST_DIR}/disclosure-scan/missing-baseline.txt")
file(REMOVE "${missing_baseline}")
run_scan_baseline("${JW_SOURCE_DIR}" "${missing_baseline}" 2
  "baseline is missing or unreadable")
math(EXPR control_count "${control_count} + 1")

# An oversized file is refused rather than scanned unbounded.
stage_tree(oversized root)
string(REPEAT "x" 1048577 padding)
file(APPEND "${root}/docs/supported.md" "${padding}")
run_scan("${root}" 2 "file exceeds")
math(EXPR control_count "${control_count} + 1")

message(STATUS "disclosure_scan: ${control_count} controls ran")
