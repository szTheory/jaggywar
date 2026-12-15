cmake_minimum_required(VERSION 3.20)
# Checks on the public support page and the development guide.
#   JW_SOURCE_DIR  repository root (required)
#   JW_TEST_DIR    scratch directory for the controls (required unless JW_MODE is check)
#   JW_DOC_ROOT    root holding the files to check (default JW_SOURCE_DIR)
#   JW_MODE        check runs only the checks on JW_DOC_ROOT; otherwise the checks
#                  run on the source tree and then every control runs
# Every failure reports a JW_DOCS: marker on stderr.
if(NOT DEFINED JW_SOURCE_DIR OR "${JW_SOURCE_DIR}" STREQUAL "")
  message(FATAL_ERROR "JW_DOCS: JW_SOURCE_DIR is required")
endif()
if(NOT DEFINED JW_DOC_ROOT OR "${JW_DOC_ROOT}" STREQUAL "")
  set(JW_DOC_ROOT "${JW_SOURCE_DIR}")
endif()
if(NOT DEFINED JW_MODE)
  set(JW_MODE "full")
endif()
if(NOT JW_MODE STREQUAL "check" AND (NOT DEFINED JW_TEST_DIR OR "${JW_TEST_DIR}" STREQUAL ""))
  message(FATAL_ERROR "JW_DOCS: JW_TEST_DIR is required")
endif()

function(read_doc root relative out)
  if(NOT EXISTS "${root}/${relative}")
    message(FATAL_ERROR "JW_DOCS: ${relative} is missing")
  endif()
  file(READ "${root}/${relative}" text)
  set(${out} "${text}" PARENT_SCOPE)
endfunction()

function(require_term text term where)
  string(FIND "${text}" "${term}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "JW_DOCS: ${where} does not contain '${term}'")
  endif()
endfunction()

function(forbid_term text term where)
  string(FIND "${text}" "${term}" at)
  if(NOT at EQUAL -1)
    message(FATAL_ERROR "JW_DOCS: ${where} contains '${term}'")
  endif()
endfunction()

# The text of a "## heading" section up to the next "## " heading (or the end).
function(section_of text heading where out)
  set(marker "\n## ${heading}\n")
  string(FIND "${text}" "${marker}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "JW_DOCS: ${where} has no section '## ${heading}'")
  endif()
  string(LENGTH "${marker}" marker_length)
  math(EXPR start "${at} + ${marker_length}")
  string(SUBSTRING "${text}" ${start} -1 rest)
  string(FIND "${rest}" "\n## " next)
  if(NOT next EQUAL -1)
    string(SUBSTRING "${rest}" 0 ${next} rest)
  endif()
  set(${out} "${rest}" PARENT_SCOPE)
endfunction()

function(check_support_page root)
  read_doc("${root}" docs/supported.md page)
  set(sections
    "Boot and content|development direct load|retail boot"
    "Video standard|PAL|NTSC"
    "Cartridge and EEPROM|cartridge|EEPROM|JW_UNSUPPORTED"
    "Controls|logical"
    "Accessories and expansions|Jaguar CD"
    "Graphics and audio hardware|JERRY"
    "The 68000 CPU|partial|JW_FAULT_UNSUPPORTED_OPCODE|native-contract.md#work-input-and-output"
    "Hosts and platforms|macOS|Linux|Windows")
  foreach(entry IN LISTS sections)
    string(REPLACE "|" ";" words "${entry}")
    list(POP_FRONT words heading)
    section_of("${page}" "${heading}" docs/supported.md body)
    require_term("${body}" "**Supported:**" "docs/supported.md section '${heading}'")
    require_term("${body}" "**Not supported:**" "docs/supported.md section '${heading}'")
    foreach(word IN LISTS words)
      require_term("${body}" "${word}" "docs/supported.md section '${heading}'")
    endforeach()
  endforeach()
  section_of("${page}" "Reading this page" docs/supported.md ignored)

  read_doc("${root}" README.md readme)
  require_term("${readme}" "docs/supported.md" README.md)
  require_term("${readme}" "gameplay-support-reference" README.md)
  read_doc("${root}" docs/native-contract.md contract)
  require_term("${contract}" "supported.md" docs/native-contract.md)
  read_doc("${root}" docs/development-guest.md guide)
  require_term("${guide}" "gameplay-support-reference" docs/development-guest.md)

  foreach(private .planning /Users/ .local/ "Application Support")
    forbid_term("${page}" "${private}" docs/supported.md)
    forbid_term("${guide}" "${private}" docs/development-guest.md)
  endforeach()
endfunction()

function(run_checks root)
  check_support_page("${root}")
endfunction()

if(JW_MODE STREQUAL "check")
  run_checks("${JW_DOC_ROOT}")
  return()
endif()

run_checks("${JW_SOURCE_DIR}")

set(control_count 0)
# Copy the checked files into a scratch root, change one string, and require
# the checks to fail with a JW_DOCS: marker that contains the expected text.
function(control name file find replace expected)
  set(root "${JW_TEST_DIR}/support-docs/${name}")
  file(REMOVE_RECURSE "${root}")
  file(MAKE_DIRECTORY "${root}")
  file(COPY "${JW_SOURCE_DIR}/README.md" DESTINATION "${root}")
  file(COPY "${JW_SOURCE_DIR}/docs" DESTINATION "${root}")
  file(COPY "${JW_SOURCE_DIR}/cmake/PrepareLocalArtifact.cmake"
            "${JW_SOURCE_DIR}/cmake/PrepareGameplayArtifact.cmake" DESTINATION "${root}/cmake")
  file(COPY "${JW_SOURCE_DIR}/tools/rebuild-compiled-guest.sh" DESTINATION "${root}/tools")
  file(READ "${root}/${file}" before)
  string(REPLACE "${find}" "${replace}" after "${before}")
  if(after STREQUAL before)
    message(FATAL_ERROR "JW_DOCS: control ${name} did not change ${file}")
  endif()
  file(WRITE "${root}/${file}" "${after}")
  execute_process(COMMAND "${CMAKE_COMMAND}" -DJW_SOURCE_DIR=${JW_SOURCE_DIR}
      -DJW_MODE=check -DJW_DOC_ROOT=${root} -P "${CMAKE_CURRENT_LIST_FILE}"
    RESULT_VARIABLE result OUTPUT_QUIET ERROR_VARIABLE errors)
  if(NOT result STREQUAL "1")
    message(FATAL_ERROR "JW_DOCS: control ${name} exited ${result}, expected 1: ${errors}")
  endif()
  string(FIND "${errors}" "JW_DOCS:" marker)
  string(FIND "${errors}" "${expected}" reason)
  if(marker EQUAL -1 OR reason EQUAL -1)
    message(FATAL_ERROR "JW_DOCS: control ${name} failed without '${expected}': ${errors}")
  endif()
  math(EXPR count "${control_count} + 1")
  set(control_count ${count} PARENT_SCOPE)
endfunction()

control(no-video-heading docs/supported.md "## Video standard" "## Video" "no section '## Video standard'")
control(no-readme-link README.md "docs/supported.md" "docs/other.md" "README.md does not contain 'docs/supported.md'")
control(no-contract-link docs/native-contract.md "supported.md" "other.md" "docs/native-contract.md does not contain 'supported.md'")
control(no-pal docs/supported.md "PAL" "" "section 'Video standard' does not contain 'PAL'")
control(private-locator docs/supported.md "# What Jaggywar supports" "# What Jaggywar supports .planning" "contains '.planning'")

message(STATUS "JW_DOCS: ${control_count} controls ran")
