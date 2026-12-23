cmake_minimum_required(VERSION 3.20)
# Measure fields per run on the deterministic NTSC handoff fixture and validate
# the machine-readable public progress projection.
#   JW_SOURCE_DIR  repository root (required)
#   JW_HARNESS     the jw-test-run-field executable (required in full mode)
#   JW_TEST_DIR    scratch directory for the controls (required in full mode)
#   JW_PROJECTION  projection file (default JW_SOURCE_DIR/docs/progress-projection.json)
#   JW_MODE        check runs only the projection validation; otherwise the harness
#                  runs first and then every control runs
#   JW_EXPECTED_RUNS / JW_EXPECTED_FIELDS  the measured counts, handed to a
#                  check-mode run so a control does not re-run the harness
# Every failure reports a run_field_unit: marker on stderr.
if(NOT DEFINED JW_SOURCE_DIR OR "${JW_SOURCE_DIR}" STREQUAL "")
  message(FATAL_ERROR "run_field_unit: JW_SOURCE_DIR is required")
endif()
if(NOT DEFINED JW_MODE OR "${JW_MODE}" STREQUAL "")
  set(JW_MODE "full")
endif()
if(NOT DEFINED JW_PROJECTION OR "${JW_PROJECTION}" STREQUAL "")
  set(JW_PROJECTION "${JW_SOURCE_DIR}/docs/progress-projection.json")
endif()

set(JW_RUN_FIELD_MAX_BYTES 65537)

# GET a leaf and fail with the named reason if it is missing or malformed.
function(projection_get out reason json)
  string(JSON value ERROR_VARIABLE error GET "${json}" ${ARGN})
  if(error)
    message(FATAL_ERROR "run_field_unit: ${reason}")
  endif()
  set(${out} "${value}" PARENT_SCOPE)
endfunction()

# TYPE a node and fail with the named reason if it is missing or malformed.
function(projection_type out reason json)
  string(JSON type ERROR_VARIABLE error TYPE "${json}" ${ARGN})
  if(error)
    message(FATAL_ERROR "run_field_unit: ${reason}")
  endif()
  set(${out} "${type}" PARENT_SCOPE)
endfunction()

function(validate_projection file expected_runs expected_fields)
  if(NOT EXISTS "${file}" OR IS_DIRECTORY "${file}" OR IS_SYMLINK "${file}")
    message(FATAL_ERROR "run_field_unit: projection_missing")
  endif()
  file(SIZE "${file}" size)
  if(size LESS 1 OR size GREATER ${JW_RUN_FIELD_MAX_BYTES})
    message(FATAL_ERROR "run_field_unit: projection_size")
  endif()
  file(READ "${file}" json)

  projection_get(schema schema "${json}" schema)
  if(NOT schema EQUAL 1)
    message(FATAL_ERROR "run_field_unit: schema")
  endif()
  projection_get(milestone schema "${json}" milestone)
  if(NOT milestone STREQUAL "v0.20")
    message(FATAL_ERROR "run_field_unit: schema")
  endif()

  projection_get(run_ticks run_ticks "${json}" units run_ticks)
  projection_get(clocks run_ticks "${json}" units system_clocks_per_tick)
  projection_get(clock_hz run_ticks "${json}" units system_clock_hz)
  if(NOT run_ticks EQUAL 131072 OR NOT clocks EQUAL 9 OR
     NOT clock_hz EQUAL 26590906)
    message(FATAL_ERROR "run_field_unit: run_ticks")
  endif()

  projection_get(runs_measured runs_measured "${json}" units runs_measured)
  if(NOT runs_measured MATCHES "^[0-9]+$" OR runs_measured LESS 1)
    message(FATAL_ERROR "run_field_unit: runs_measured")
  endif()
  if(NOT runs_measured EQUAL expected_runs)
    message(FATAL_ERROR "run_field_unit: runs_measured")
  endif()
  projection_get(fields_measured fields_measured "${json}" units fields_measured)
  if(NOT fields_measured MATCHES "^[0-9]+$" OR
     NOT fields_measured EQUAL expected_fields)
    message(FATAL_ERROR "run_field_unit: fields_measured")
  endif()

  # The ratio is an exact integer comparison; string(JSON) returns numbers as
  # strings and math(EXPR) is integer-only, so the decimal ratio is display-only.
  math(EXPR scaled "${expected_fields} * 100 / ${expected_runs}")
  if(scaled LESS 260 OR scaled GREATER 270)
    message(FATAL_ERROR "run_field_unit: fields_per_run")
  endif()

  # The display ratio is load-bearing, not cosmetic: units.fields_per_run must
  # equal the measured fields/runs ratio rounded to two decimals. string(JSON)
  # returns a JSON number as a float string (2.66 -> "2.6600000000000001"), so
  # parse it to integer hundredths rather than comparing the text.
  projection_get(fields_per_run fields_per_run "${json}" units fields_per_run)
  if(NOT "${fields_per_run}" MATCHES "^[0-9]+[.][0-9]+$")
    message(FATAL_ERROR "run_field_unit: fields_per_run")
  endif()
  string(REGEX MATCH "^([0-9]+)[.]([0-9]+)$" ratio_parts "${fields_per_run}")
  set(ratio_whole "${CMAKE_MATCH_1}")
  set(ratio_frac "${CMAKE_MATCH_2}000")
  string(SUBSTRING "${ratio_frac}" 0 3 ratio_milli)
  math(EXPR ratio_hundredths "(${ratio_whole} * 1000 + ${ratio_milli} + 5) / 10")
  math(EXPR expected_hundredths
    "(${expected_fields} * 100 + ${expected_runs} / 2) / ${expected_runs}")
  if(NOT ratio_hundredths EQUAL expected_hundredths)
    message(FATAL_ERROR "run_field_unit: fields_per_run")
  endif()

  # The basis and source fields must be present, and the source must name the
  # harness that produced the ratio, so the public figure stays traceable.
  projection_get(field_basis field_basis "${json}" units field_basis)
  if("${field_basis}" STREQUAL "")
    message(FATAL_ERROR "run_field_unit: field_basis")
  endif()
  projection_get(fields_per_run_source fields_per_run_source "${json}"
    units fields_per_run_source)
  if(NOT "${fields_per_run_source}" MATCHES "jw_run_field_unit")
    message(FATAL_ERROR "run_field_unit: fields_per_run_source")
  endif()
  projection_get(run_seconds run_seconds "${json}" units run_seconds)
  if(NOT "${run_seconds}" MATCHES "^[0-9]+[.][0-9]+$")
    message(FATAL_ERROR "run_field_unit: run_seconds")
  endif()
  # The display figure is load-bearing, not cosmetic: its first eight decimal
  # places must equal run_ticks * system_clocks_per_tick / system_clock_hz (the
  # integer floor), so a stale value fails even though the tick and clock figures
  # above are pinned. The projection carries 0.0443628359 for 131072 x 9 /
  # 26590906 = 0.044362835925..., whose first eight decimal places are 04436283.
  string(REGEX MATCH "^[0-9]+[.]([0-9]+)$" seconds_parts "${run_seconds}")
  set(seconds_frac "${CMAKE_MATCH_1}00000000")
  string(SUBSTRING "${seconds_frac}" 0 8 shown_seconds_frac)
  math(EXPR expected_seconds_frac
    "${run_ticks} * ${clocks} * 100000000 / ${clock_hz}")
  string(LENGTH "${expected_seconds_frac}" expected_seconds_length)
  if(expected_seconds_length LESS 8)
    math(EXPR seconds_pad "8 - ${expected_seconds_length}")
    string(REPEAT "0" ${seconds_pad} seconds_pad_zeros)
    set(expected_seconds_frac "${seconds_pad_zeros}${expected_seconds_frac}")
  endif()
  if(NOT "${shown_seconds_frac}" STREQUAL "${expected_seconds_frac}")
    message(FATAL_ERROR "run_field_unit: run_seconds")
  endif()

  projection_get(native_completed schema "${json}" native_run last_completed)
  projection_get(native_changed schema "${json}" native_run last_changed)
  if(NOT native_completed EQUAL 222 OR NOT native_changed EQUAL 231)
    message(FATAL_ERROR "run_field_unit: schema")
  endif()

  # A run placed in a field slot (222) is rejected: the derived guest field is
  # native run x measured fields per run, rounded to the nearest field.
  projection_get(guest_completed run_in_field_slot "${json}"
    guest_field_estimate last_completed)
  math(EXPR expected_completed "(${native_completed} * ${expected_fields} + 50) / 100")
  if(NOT guest_completed EQUAL expected_completed)
    message(FATAL_ERROR "run_field_unit: run_in_field_slot")
  endif()
  projection_get(guest_changed run_in_field_slot "${json}"
    guest_field_estimate last_changed)
  math(EXPR expected_changed "(${native_changed} * ${expected_fields} + 50) / 100")
  if(NOT guest_changed EQUAL expected_changed)
    message(FATAL_ERROR "run_field_unit: run_in_field_slot")
  endif()

  projection_get(guest_basis guest_field_basis "${json}" guest_field_estimate basis)
  if("${guest_basis}" STREQUAL "")
    message(FATAL_ERROR "run_field_unit: guest_field_basis")
  endif()

  projection_get(title_marker unlike_units "${json}"
    guest_field_estimate title_marker)
  projection_get(playable_marker unlike_units "${json}"
    guest_field_estimate playable_marker)
  if(NOT title_marker EQUAL 1838 OR NOT playable_marker EQUAL 3060)
    message(FATAL_ERROR "run_field_unit: unlike_units")
  endif()
  # A run subtracted from a field (1838 - 222) is rejected: both terms are guest
  # fields, so the distance is the title marker minus the derived guest field.
  projection_get(fields_to_title unlike_units "${json}"
    guest_field_estimate fields_to_title)
  math(EXPR expected_distance "${title_marker} - ${guest_completed}")
  if(NOT fields_to_title EQUAL expected_distance)
    message(FATAL_ERROR "run_field_unit: unlike_units")
  endif()

  projection_type(claims_type claims "${json}" claims)
  if(NOT claims_type STREQUAL "OBJECT")
    message(FATAL_ERROR "run_field_unit: claims")
  endif()
  foreach(claim title playable)
    projection_type(claim_type claims "${json}" claims ${claim})
    if(NOT claim_type STREQUAL "BOOLEAN")
      message(FATAL_ERROR "run_field_unit: claims")
    endif()
    projection_get(claim_value claims "${json}" claims ${claim})
    # CMake reads a JSON boolean false as OFF; a true claim is truthy.
    if(claim_value)
      message(FATAL_ERROR "run_field_unit: claims")
    endif()
  endforeach()

  projection_get(digest projection_digest "${json}" prior_projection_digest)
  string(LENGTH "${digest}" digest_length)
  string(REGEX MATCH "^[0-9a-f]+$" digest_hex "${digest}")
  if(NOT digest_length EQUAL 64 OR NOT digest_hex STREQUAL digest)
    message(FATAL_ERROR "run_field_unit: projection_digest")
  endif()
  projection_get(source projection_digest "${json}" prior_projection_source)
  if("${source}" STREQUAL "")
    message(FATAL_ERROR "run_field_unit: projection_digest")
  endif()
endfunction()

if(JW_MODE STREQUAL "check")
  if(NOT DEFINED JW_EXPECTED_RUNS OR NOT DEFINED JW_EXPECTED_FIELDS)
    message(FATAL_ERROR "run_field_unit: schema")
  endif()
  validate_projection("${JW_PROJECTION}" "${JW_EXPECTED_RUNS}"
    "${JW_EXPECTED_FIELDS}")
  return()
endif()

if(NOT DEFINED JW_HARNESS OR NOT EXISTS "${JW_HARNESS}")
  message(FATAL_ERROR "run_field_unit: harness")
endif()
if(NOT DEFINED JW_TEST_DIR OR "${JW_TEST_DIR}" STREQUAL "")
  message(FATAL_ERROR "run_field_unit: JW_TEST_DIR is required")
endif()

# Read the run budget from the core so it cannot drift silently.
file(READ "${JW_SOURCE_DIR}/src/libretro/core.c" core)
string(REGEX MATCH "JW_LIBRETRO_RUN_TICKS = ([0-9]+)" run_ticks_match "${core}")
if("${run_ticks_match}" STREQUAL "" OR NOT CMAKE_MATCH_1 EQUAL 131072)
  message(FATAL_ERROR "run_field_unit: run_ticks")
endif()
set(run_ticks ${CMAKE_MATCH_1})

execute_process(COMMAND "${JW_HARNESS}" --runs 100 --run-ticks ${run_ticks}
  RESULT_VARIABLE harness_result OUTPUT_VARIABLE harness_output
  ERROR_VARIABLE harness_error TIMEOUT 60)
if(NOT harness_result STREQUAL "0")
  message(FATAL_ERROR "run_field_unit: harness (${harness_result}): ${harness_error}")
endif()
string(REPLACE "\r\n" "\n" harness_output "${harness_output}")
string(REGEX MATCH "runs=([0-9]+) fields=([0-9]+)" measured "${harness_output}")
if("${measured}" STREQUAL "")
  message(FATAL_ERROR "run_field_unit: harness output")
endif()
set(measured_runs ${CMAKE_MATCH_1})
set(measured_fields ${CMAKE_MATCH_2})
if(NOT measured_runs EQUAL 100)
  message(FATAL_ERROR "run_field_unit: runs_measured")
endif()

validate_projection("${JW_PROJECTION}" "${measured_runs}" "${measured_fields}")
math(EXPR measured_scaled "${measured_fields} * 100 / ${measured_runs}")

# The unmutated projection passes in check mode, so a control failure is the
# mutation and not the check-mode path.
execute_process(COMMAND "${CMAKE_COMMAND}"
    "-DJW_SOURCE_DIR=${JW_SOURCE_DIR}"
    "-DJW_MODE=check"
    "-DJW_PROJECTION=${JW_PROJECTION}"
    "-DJW_EXPECTED_RUNS=${measured_runs}"
    "-DJW_EXPECTED_FIELDS=${measured_fields}"
    -P "${CMAKE_CURRENT_LIST_FILE}"
  RESULT_VARIABLE check_result OUTPUT_QUIET ERROR_VARIABLE check_errors)
if(NOT check_result STREQUAL "0")
  message(FATAL_ERROR "run_field_unit: the unmutated projection failed in check mode: ${check_errors}")
endif()

set(control_count 0)

# Run check mode against a projection path and require exit 1 with the marker
# and the named reason.
function(require_projection_failure projection expected)
  execute_process(COMMAND "${CMAKE_COMMAND}"
      "-DJW_SOURCE_DIR=${JW_SOURCE_DIR}"
      "-DJW_MODE=check"
      "-DJW_PROJECTION=${projection}"
      "-DJW_EXPECTED_RUNS=${measured_runs}"
      "-DJW_EXPECTED_FIELDS=${measured_fields}"
      -P "${CMAKE_CURRENT_LIST_FILE}"
    RESULT_VARIABLE result OUTPUT_QUIET ERROR_VARIABLE errors)
  if(NOT result STREQUAL "1")
    message(FATAL_ERROR "run_field_unit: control exited ${result}, expected 1: ${errors}")
  endif()
  string(REGEX REPLACE "[ \n\t]+" " " errors "${errors}")
  string(FIND "${errors}" "run_field_unit:" marker)
  string(FIND "${errors}" "${expected}" reason)
  if(marker EQUAL -1 OR reason EQUAL -1)
    message(FATAL_ERROR "run_field_unit: control failed without '${expected}': ${errors}")
  endif()
endfunction()

# Copy the projection into scratch, apply one string mutation, and require the
# check-mode run to fail with the named reason. A mutation that changes nothing
# fails the control here.
function(control name find replace expected)
  set(root "${JW_TEST_DIR}/run-field-unit/${name}")
  file(REMOVE_RECURSE "${root}")
  file(MAKE_DIRECTORY "${root}")
  file(COPY "${JW_PROJECTION}" DESTINATION "${root}")
  get_filename_component(copied "${JW_PROJECTION}" NAME)
  file(READ "${root}/${copied}" before)
  string(REPLACE "${find}" "${replace}" after "${before}")
  if(after STREQUAL before)
    message(FATAL_ERROR "run_field_unit: control ${name} did not change the projection")
  endif()
  file(WRITE "${root}/${copied}" "${after}")
  require_projection_failure("${root}/${copied}" "${expected}")
  math(EXPR count "${control_count} + 1")
  set(control_count ${count} PARENT_SCOPE)
endfunction()

# Copy the projection and remove it, so the missing-file path is exercised.
function(control_missing name expected)
  set(root "${JW_TEST_DIR}/run-field-unit/${name}")
  file(REMOVE_RECURSE "${root}")
  file(MAKE_DIRECTORY "${root}")
  file(COPY "${JW_PROJECTION}" DESTINATION "${root}")
  get_filename_component(copied "${JW_PROJECTION}" NAME)
  file(REMOVE "${root}/${copied}")
  require_projection_failure("${root}/${copied}" "${expected}")
  math(EXPR count "${control_count} + 1")
  set(control_count ${count} PARENT_SCOPE)
endfunction()

# Copy the projection and pad it past the size bound.
function(control_oversized name expected)
  set(root "${JW_TEST_DIR}/run-field-unit/${name}")
  file(REMOVE_RECURSE "${root}")
  file(MAKE_DIRECTORY "${root}")
  file(COPY "${JW_PROJECTION}" DESTINATION "${root}")
  get_filename_component(copied "${JW_PROJECTION}" NAME)
  string(REPEAT " " 66000 padding)
  file(APPEND "${root}/${copied}" "${padding}")
  require_projection_failure("${root}/${copied}" "${expected}")
  math(EXPR count "${control_count} + 1")
  set(control_count ${count} PARENT_SCOPE)
endfunction()

# A run placed in a field slot: the derived guest field becomes the native run.
control(run_in_field_slot "\"last_completed\": 591" "\"last_completed\": 222"
  "run_in_field_slot")
# A run subtracted from a field: 1838 - 222 instead of 1838 - 591.
control(unlike_units "\"fields_to_title\": 1247" "\"fields_to_title\": 1616"
  "unlike_units")
# Zero runs is rejected before any division.
control(zero_runs "\"runs_measured\": 100" "\"runs_measured\": 0" "runs_measured")
# A true claim flag is rejected.
control(claims "\"title\": false" "\"title\": true" "claims")
# A truncated digest is rejected.
control(bad_digest "beb54358d22ba85193ee9d2ccb18a95e6afaa720f96b5494db7e40ff8e017cdd"
  "beb54358d22ba85193ee9d2ccb18a95e6afaa720f96b5494db7e40ff8e017cd" "projection_digest")
# A stale measured count is rejected.
control(stale_fields "\"fields_measured\": 266" "\"fields_measured\": 267"
  "fields_measured")
# A missing projection is rejected.
control_missing(missing_projection "projection_missing")
# An oversized projection is rejected.
control_oversized(oversized_projection "projection_size")
# The display ratio drifts from the measured 266/100.
control(fields_per_run "\"fields_per_run\": 2.66" "\"fields_per_run\": 2.67"
  "fields_per_run")
# The ratio source no longer names the harness.
control(fields_per_run_source
  "\"fields_per_run_source\": \"jw_run_field_unit\""
  "\"fields_per_run_source\": \"other\"" "fields_per_run_source")
# A stale run_seconds is rejected even though the tick and clock figures above
# are pinned: 0.5 is shape-valid but disagrees with 131072 x 9 / 26590906.
control(run_seconds "\"run_seconds\": 0.0443628359" "\"run_seconds\": 0.5"
  "run_seconds")

message(STATUS "run_field_unit: runs=${measured_runs} fields=${measured_fields} scaled=${measured_scaled} controls=${control_count}")
