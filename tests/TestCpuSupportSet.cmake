cmake_minimum_required(VERSION 3.20)
# The supported-set statement and the CPU wording of the public documents.
#   JW_SOURCE_DIR  repository root (required)
#   JW_CLASSES     the jw-test-opcode-classes executable (required)
#   JW_TEST_DIR    scratch directory for the controls (required unless JW_MODE is check)
#   JW_DOC_ROOT    root holding the files to check (default JW_SOURCE_DIR)
#   JW_MODE        check runs only the checks on JW_DOC_ROOT; otherwise the checks
#                  run on the source tree and then every control runs
#   JW_SUMMARY_FILE optional; a file holding the expected --statement summary text.
#                  Full mode generates it once and passes it to every control, so a
#                  check does not re-run the sweep. A direct check-mode run without
#                  it falls back to generating the text from the binary.
#   JW_FORMS_FILE  the same for --statement forms.
# Every failure reports a JW_CPU_DOCS: marker on stderr.
#
# Maintenance rule: after a form row is added to tests/cpu_pairs.h or
# tests/cpu_breadth.h, regenerate both blocks and paste them between their
# markers. The test fails until that is done:
#   jw-test-opcode-classes --statement summary   -> docs/supported.md,
#       between the jw:cpu-summary markers
#   jw-test-opcode-classes --statement forms     -> docs/native-contract.md,
#       between the jw:cpu-forms markers
if(NOT DEFINED JW_SOURCE_DIR OR "${JW_SOURCE_DIR}" STREQUAL "")
  message(FATAL_ERROR "JW_CPU_DOCS: JW_SOURCE_DIR is required")
endif()
if(NOT DEFINED JW_CLASSES OR NOT EXISTS "${JW_CLASSES}")
  message(FATAL_ERROR "JW_CPU_DOCS: JW_CLASSES is required and must exist")
endif()
if(NOT DEFINED JW_DOC_ROOT OR "${JW_DOC_ROOT}" STREQUAL "")
  set(JW_DOC_ROOT "${JW_SOURCE_DIR}")
endif()
if(NOT DEFINED JW_MODE)
  set(JW_MODE "full")
endif()
if(NOT JW_MODE STREQUAL "check" AND (NOT DEFINED JW_TEST_DIR OR "${JW_TEST_DIR}" STREQUAL ""))
  message(FATAL_ERROR "JW_CPU_DOCS: JW_TEST_DIR is required")
endif()

# Documents that describe the CPU: each must call it partial.
set(JW_CPU_DOCUMENTS README.md docs/supported.md docs/native-contract.md docs/development-guest.md)
# Documents that mention the 68000 without describing the CPU, each with the reason.
set(JW_INCIDENTAL_DOCUMENTS
  "docs/av-diagnostic.md|mentions the real 68000 only to disclaim modelling of its bus hazards and cycles"
  "docs/diagnostic.md|cites the manual for the hand-derived values of one diagnostic program, not for CPU coverage"
  "docs/reproducible-evidence.md|names the 68000 only to classify the next unmodeled access in the measured replay progress, not for CPU coverage"
  "docs/policy-boot.md|states the 68000's documented reset vectors and the profile 6 policy entry state, not CPU coverage")

function(read_doc root relative out)
  if(NOT EXISTS "${root}/${relative}")
    message(FATAL_ERROR "JW_CPU_DOCS: ${relative} is missing")
  endif()
  file(READ "${root}/${relative}" text)
  string(REPLACE "\r\n" "\n" text "${text}")
  set(${out} "${text}" PARENT_SCOPE)
endfunction()

# The text between two marker comments, without the newline after the opener
# and the newline before the closer.
function(block_of text name where out)
  set(opener "<!-- jw:${name}:begin -->\n")
  set(closer "<!-- jw:${name}:end -->")
  string(FIND "${text}" "${opener}" begin)
  string(FIND "${text}" "${closer}" end)
  if(begin EQUAL -1 OR end EQUAL -1 OR end LESS begin)
    message(FATAL_ERROR "JW_CPU_DOCS: ${where} has no jw:${name} block")
  endif()
  string(LENGTH "${opener}" opener_length)
  math(EXPR start "${begin} + ${opener_length}")
  math(EXPR length "${end} - ${start}")
  if(length LESS 1)
    message(FATAL_ERROR "JW_CPU_DOCS: ${where} has an empty jw:${name} block")
  endif()
  string(SUBSTRING "${text}" ${start} ${length} block)
  set(${out} "${block}" PARENT_SCOPE)
endfunction()

function(generated kind out)
  execute_process(COMMAND "${JW_CLASSES}" --statement ${kind}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
  if(NOT result STREQUAL "0" OR "${output}" STREQUAL "")
    message(FATAL_ERROR "JW_CPU_DOCS: jw-test-opcode-classes --statement ${kind} failed (${result}): ${error}")
  endif()
  string(REPLACE "\r\n" "\n" output "${output}")
  set(${out} "${output}" PARENT_SCOPE)
endfunction()

function(check_blocks root)
  read_doc("${root}" docs/supported.md page)
  read_doc("${root}" docs/native-contract.md contract)
  block_of("${page}" cpu-summary docs/supported.md shown)
  if(DEFINED JW_SUMMARY_FILE AND EXISTS "${JW_SUMMARY_FILE}")
    file(READ "${JW_SUMMARY_FILE}" expected)
    string(REPLACE "\r\n" "\n" expected "${expected}")
  else()
    generated(summary expected)
  endif()
  if(NOT "${shown}" STREQUAL "${expected}")
    message(FATAL_ERROR "JW_CPU_DOCS: the jw:cpu-summary block of docs/supported.md differs from 'jw-test-opcode-classes --statement summary'; regenerate it")
  endif()
  block_of("${contract}" cpu-forms docs/native-contract.md shown)
  if(DEFINED JW_FORMS_FILE AND EXISTS "${JW_FORMS_FILE}")
    file(READ "${JW_FORMS_FILE}" expected)
    string(REPLACE "\r\n" "\n" expected "${expected}")
  else()
    generated(forms expected)
  endif()
  if(NOT "${shown}" STREQUAL "${expected}")
    message(FATAL_ERROR "JW_CPU_DOCS: the jw:cpu-forms block of docs/native-contract.md differs from 'jw-test-opcode-classes --statement forms'; regenerate it")
  endif()
endfunction()

# 24428 prints as 24,428 (counts here have at most six digits).
function(grouped value out)
  string(REGEX REPLACE "^([0-9]+)([0-9][0-9][0-9])$" "\\1,\\2" text "${value}")
  set(${out} "${text}" PARENT_SCOPE)
endfunction()

# The profile 4 accepted count the test program reports on its default run. The
# full mode measures it once and hands it to the check-mode runs of the controls.
function(p4_count out)
  execute_process(COMMAND "${JW_CLASSES}" RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 120)
  string(REGEX MATCH "accepted4: profile4=([0-9]+)" matched "${output}")
  if(NOT result STREQUAL "0" OR "${matched}" STREQUAL "")
    message(FATAL_ERROR "JW_CPU_DOCS: jw-test-opcode-classes did not report the profile 4 accepted count (${result}): ${error}")
  endif()
  set(${out} "${CMAKE_MATCH_1}" PARENT_SCOPE)
endfunction()

# The CPU section names profile 4, and the profile 4 count of the summary block is
# the count the test program measures.
function(check_profile4 root)
  read_doc("${root}" docs/supported.md page)
  string(FIND "${page}" "\n## The 68000 CPU\n" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "JW_CPU_DOCS: docs/supported.md has no '## The 68000 CPU' section")
  endif()
  string(SUBSTRING "${page}" ${at} -1 section)
  string(FIND "${section}" "On profile 4 the supported set also includes" named)
  if(named EQUAL -1)
    message(FATAL_ERROR "JW_CPU_DOCS: the 68000 CPU section of docs/supported.md does not name profile 4")
  endif()
  if(DEFINED JW_P4_ACCEPTED)
    set(count "${JW_P4_ACCEPTED}")
  else()
    p4_count(count)
  endif()
  grouped("${count}" shown)
  string(FIND "${section}" "and ${shown} on profile 4" found)
  if(found EQUAL -1)
    message(FATAL_ERROR "JW_CPU_DOCS: docs/supported.md does not state ${shown} words accepted on profile 4")
  endif()
endfunction()

function(check_partial root)
  foreach(document IN LISTS JW_CPU_DOCUMENTS)
    read_doc("${root}" "${document}" text)
    string(FIND "${text}" "partial" at)
    if(at EQUAL -1)
      message(FATAL_ERROR "JW_CPU_DOCS: ${document} describes the CPU and does not say it is partial")
    endif()
  endforeach()
  read_doc("${root}" docs/supported.md page)
  string(FIND "${page}" "The CPU is partial." at)
  if(at EQUAL -1)
    message(FATAL_ERROR "JW_CPU_DOCS: docs/supported.md does not say 'The CPU is partial.'")
  endif()
endfunction()

# Every document that names the 68000 is a CPU document or a recorded exception.
function(check_coverage root)
  set(known ${JW_CPU_DOCUMENTS})
  foreach(entry IN LISTS JW_INCIDENTAL_DOCUMENTS)
    string(REPLACE "|" ";" parts "${entry}")
    list(GET parts 0 path)
    list(APPEND known "${path}")
  endforeach()
  file(GLOB pages RELATIVE "${root}" "${root}/docs/*.md")
  foreach(page README.md ${pages})
    read_doc("${root}" "${page}" text)
    string(FIND "${text}" "68000" at)
    if(NOT at EQUAL -1 AND NOT page IN_LIST known)
      message(FATAL_ERROR "JW_CPU_DOCS: ${page} mentions the 68000 and is neither a CPU document nor a recorded incidental one")
    endif()
  endforeach()
endfunction()

# Every committed corpus slice has its digest recorded in the contract.
function(check_digests root)
  read_doc("${root}" docs/native-contract.md contract)
  file(GLOB slices "${JW_SOURCE_DIR}/tests/data/*")
  list(LENGTH slices count)
  if(count LESS 1)
    message(FATAL_ERROR "JW_CPU_DOCS: tests/data holds no corpus slice")
  endif()
  foreach(slice IN LISTS slices)
    file(SHA256 "${slice}" digest)
    string(FIND "${contract}" "${digest}" at)
    if(at EQUAL -1)
      get_filename_component(name "${slice}" NAME)
      message(FATAL_ERROR "JW_CPU_DOCS: docs/native-contract.md does not record the SHA-256 of tests/data/${name}")
    endif()
  endforeach()
endfunction()

# No private locator, home path or local directory name in a public document.
# The strings are assembled from fragments so this file never holds them.
function(check_private root)
  set(forbidden ".plan" "ning" "/Us" "ers/" ".lo" "cal/" "Application " "Support" "/ho" "me/")
  file(GLOB pages RELATIVE "${root}" "${root}/docs/*.md")
  list(LENGTH forbidden total)
  foreach(page README.md ${pages})
    read_doc("${root}" "${page}" text)
    set(index 0)
    while(index LESS total)
      math(EXPR next "${index} + 1")
      list(GET forbidden ${index} head)
      list(GET forbidden ${next} tail)
      string(FIND "${text}" "${head}${tail}" at)
      if(NOT at EQUAL -1)
        message(FATAL_ERROR "JW_CPU_DOCS: ${page} contains a private locator, home path or local directory name")
      endif()
      math(EXPR index "${index} + 2")
    endwhile()
  endforeach()
endfunction()

function(run_checks root)
  check_profile4("${root}")
  check_blocks("${root}")
  check_partial("${root}")
  check_coverage("${root}")
  check_digests("${root}")
  check_private("${root}")
endfunction()

if(JW_MODE STREQUAL "check")
  run_checks("${JW_DOC_ROOT}")
  return()
endif()

p4_count(JW_P4_ACCEPTED)
# Generate the expected summary once and hand the text to every control, so a
# check-mode control does not re-run the 65,536-word sweep for it.
file(MAKE_DIRECTORY "${JW_TEST_DIR}")
generated(summary generated_summary)
file(WRITE "${JW_TEST_DIR}/generated-summary.txt" "${generated_summary}")
set(JW_SUMMARY_FILE "${JW_TEST_DIR}/generated-summary.txt")
generated(forms generated_forms)
file(WRITE "${JW_TEST_DIR}/generated-forms.txt" "${generated_forms}")
set(JW_FORMS_FILE "${JW_TEST_DIR}/generated-forms.txt")
run_checks("${JW_SOURCE_DIR}")

set(control_count 0)
# Copy the checked documents into a scratch root, change one string, and require
# the checks to fail with a JW_CPU_DOCS: marker that contains the expected text.
# An empty `file` adds a new document instead.
function(control name file find replace expected)
  set(root "${JW_TEST_DIR}/cpu-set/${name}")
  file(REMOVE_RECURSE "${root}")
  file(MAKE_DIRECTORY "${root}")
  file(COPY "${JW_SOURCE_DIR}/README.md" DESTINATION "${root}")
  file(COPY "${JW_SOURCE_DIR}/docs" DESTINATION "${root}")
  if("${file}" STREQUAL "")
    file(WRITE "${root}/docs/extra-note.md" "# Note\n\nThe 68000 is mentioned here.\n")
  else()
    file(READ "${root}/${file}" before)
    string(REPLACE "${find}" "${replace}" after "${before}")
    if(after STREQUAL before)
      message(FATAL_ERROR "JW_CPU_DOCS: control ${name} did not change ${file}")
    endif()
    file(WRITE "${root}/${file}" "${after}")
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" -DJW_SOURCE_DIR=${JW_SOURCE_DIR} -DJW_CLASSES=${JW_CLASSES} -DJW_P4_ACCEPTED=${JW_P4_ACCEPTED}
      -DJW_SUMMARY_FILE=${JW_SUMMARY_FILE}
      -DJW_FORMS_FILE=${JW_FORMS_FILE}
      -DJW_MODE=check -DJW_DOC_ROOT=${root} -P "${CMAKE_CURRENT_LIST_FILE}"
    RESULT_VARIABLE result OUTPUT_QUIET ERROR_VARIABLE errors)
  if(NOT result STREQUAL "1")
    message(FATAL_ERROR "JW_CPU_DOCS: control ${name} exited ${result}, expected 1: ${errors}")
  endif()
  string(REGEX REPLACE "[ \n\t]+" " " errors "${errors}")
  string(FIND "${errors}" "JW_CPU_DOCS:" marker)
  string(FIND "${errors}" "${expected}" reason)
  if(marker EQUAL -1 OR reason EQUAL -1)
    message(FATAL_ERROR "JW_CPU_DOCS: control ${name} failed without '${expected}': ${errors}")
  endif()
  math(EXPR count "${control_count} + 1")
  set(control_count ${count} PARENT_SCOPE)
endfunction()

# One digit of the summary block: the first count.
read_doc("${JW_SOURCE_DIR}" docs/supported.md page)
string(REGEX MATCH "decoder accepts [0-9,]+ of" first_count "${page}")
if("${first_count}" STREQUAL "")
  message(FATAL_ERROR "JW_CPU_DOCS: the summary block has no accepted count to mutate")
endif()
string(REPLACE "decoder accepts " "decoder accepts 9" mutated_count "${first_count}")
# One line of the forms block: the NOP line.
control(summary-digit docs/supported.md "${first_count}" "${mutated_count}" "jw:cpu-summary block of docs/supported.md differs")
control(no-profile4-sentence docs/supported.md "On profile 4 the supported set also includes" "On profile four the supported set also includes" "does not name profile 4")
grouped("${JW_P4_ACCEPTED}" p4_display_count)
control(profile4-count docs/supported.md "and ${p4_display_count} on profile 4" "and 0 on profile 4" "does not state ${p4_display_count} words accepted on profile 4")
control(forms-line docs/native-contract.md "- `nop`\n" "" "jw:cpu-forms block of docs/native-contract.md differs")
control(no-partial-readme README.md "partial" "limited" "README.md describes the CPU and does not say it is partial")
control(no-slice-digest docs/native-contract.md "64d4024b373e9c9cadeb1cb6b3d4009d88e908722cf6ef0fe86343cf449a83f7" "digest-removed" "does not record the SHA-256 of tests/data/m68000-breadth-1.bin")
control(unlisted-document "" "" "" "extra-note.md mentions the 68000")

message(STATUS "JW_CPU_DOCS: ${control_count} controls ran")
