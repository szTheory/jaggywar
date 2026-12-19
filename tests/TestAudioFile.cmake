cmake_minimum_required(VERSION 3.20)
# Emit the full-state guest, capture its audio to a WAV, check the header and
# PCM sample for sample, then prove the shift, swap and offset controls fail.
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/VerificationRun.cmake")

function(field report key wanted label)
  string(JSON value ERROR_VARIABLE error GET "${report}" "${key}")
  if(error OR NOT "${value}" STREQUAL "${wanted}")
    message(FATAL_ERROR "${label}: ${key}=${value}, wanted ${wanted}; ${error}")
  endif()
endfunction()

# Both --wav failure paths share the "wav status" marker so a probe-mode
# rejection is distinguishable from any unrelated fatal error.
function(jw_check_wav_limit process_result report)
  if(NOT process_result STREQUAL "4")
    message(FATAL_ERROR "wav status limit: exit=${process_result}, wanted 4")
  endif()
  field("${report}" status limit_exceeded "wav status limit")
  field("${report}" admitted ON "wav status limit")
  field("${report}" executed ON "wav status limit")
  field("${report}" wav_written OFF "wav status limit")
endfunction()
function(jw_check_wav_io process_result report)
  if(NOT process_result STREQUAL "3")
    message(FATAL_ERROR "wav status io: exit=${process_result}, wanted 3")
  endif()
  field("${report}" status io_error "wav status io")
endfunction()

# Probe mode re-enters this file with a planted report and must reject it. It
# stays above the emitter so probe mode never needs JW_TEST_TOM or JW_TEST_WAV.
if(DEFINED JW_WAV_PROBE_KIND)
  file(READ "${JW_WAV_PROBE_REPORT}" report)
  if(JW_WAV_PROBE_KIND STREQUAL "limit")
    jw_check_wav_limit("${JW_PROCESS_RESULT}" "${report}")
  else()
    jw_check_wav_io("${JW_PROCESS_RESULT}" "${report}")
  endif()
  return()
endif()

# Receipts are guarded to <project>/build/, so the caller's JW_TEST_DIR must sit
# under the build tree (the guard rejects anything else).
file(MAKE_DIRECTORY "${JW_TEST_DIR}")
execute_process(COMMAND "${JW_TEST_TOM}" --emit-fixtures "${JW_TEST_DIR}"
  RESULT_VARIABLE emit_result OUTPUT_VARIABLE emit_output ERROR_VARIABLE emit_errors TIMEOUT 5)
if(NOT emit_result STREQUAL "0")
  message(FATAL_ERROR "Profile-5 fixture emission failed: ${emit_result}; ${emit_output}${emit_errors}")
endif()

file(READ "${JW_TEST_DIR}/tone-start.txt" start_text)
string(STRIP "${start_text}" start)
if(NOT start MATCHES "^[0-9]+$")
  message(FATAL_ERROR "tone-start.txt is not a decimal start: '${start_text}'")
endif()
# Pair 40 completes ceil(1280*40/9) steps after the SMODE write.
math(EXPR steps "${start}+5689")

execute_process(COMMAND "${JW_CLI}" capture --profile 5 --content "${JW_TEST_DIR}/tone.jgd"
    --steps ${steps} --pad0 0 --pad1 0 --wav "${JW_TEST_DIR}/tone.wav"
  RESULT_VARIABLE capture_result OUTPUT_VARIABLE report ERROR_VARIABLE errors TIMEOUT 10)
jw_write_receipt("${JW_TEST_DIR}/tone-capture.json" "${report}")
jw_write_receipt("${JW_TEST_DIR}/tone-capture.stderr.txt" "${errors}")
if(NOT capture_result STREQUAL "0")
  message(FATAL_ERROR "tone headless capture failed: ${capture_result}; ${errors}")
endif()

field("${report}" status ok "tone capture")
# The final advance call yields the 40th pair at the target; budget is equally
# acceptable if a pair landed one step earlier.
string(JSON stop_reason ERROR_VARIABLE stop_error GET "${report}" stop_reason)
if(stop_error OR (NOT stop_reason STREQUAL "output" AND NOT stop_reason STREQUAL "budget"))
  message(FATAL_ERROR "tone capture: stop_reason=${stop_reason}, wanted output or budget")
endif()
foreach(row "bounded_capture|ON" "audio_valid|ON" "audio_frames|40" "audio_channels|2"
    "audio_format|1" "audio_sample_rate|0" "audio_rate_numerator|26590906"
    "audio_rate_denominator|1280" "total_steps|${steps}" "wav_written|ON")
  string(REPLACE "|" ";" parts "${row}")
  list(GET parts 0 key)
  list(GET parts 1 wanted)
  field("${report}" "${key}" "${wanted}" "tone capture")
endforeach()

file(SIZE "${JW_TEST_DIR}/tone.wav" wav_size)
if(NOT wav_size EQUAL 204)
  message(FATAL_ERROR "tone.wav is ${wav_size} bytes, wanted 204")
endif()

execute_process(COMMAND "${JW_TEST_WAV}" "${JW_TEST_DIR}/tone.wav"
  RESULT_VARIABLE check_result OUTPUT_VARIABLE check_output ERROR_VARIABLE check_errors TIMEOUT 5)
jw_write_receipt("${JW_TEST_DIR}/tone-check.stdout.txt" "${check_output}")
jw_write_receipt("${JW_TEST_DIR}/tone-check.stderr.txt" "${check_errors}")
if(NOT check_result STREQUAL "0" OR NOT check_output MATCHES "wav: ok")
  message(FATAL_ERROR "tone.wav check failed: ${check_result}; ${check_output}${check_errors}")
endif()

# Each control runs the real comparison first (it must pass) and then requires
# the deliberately wrong expectation to be rejected with its marker.
foreach(control IN ITEMS shift swap offset)
  execute_process(COMMAND "${JW_TEST_WAV}" "${JW_TEST_DIR}/tone.wav" "--expect-wrong-${control}"
    RESULT_VARIABLE control_result OUTPUT_VARIABLE control_output ERROR_VARIABLE control_errors TIMEOUT 5)
  jw_write_receipt("${JW_TEST_DIR}/tone-control-${control}.stdout.txt" "${control_output}")
  jw_write_receipt("${JW_TEST_DIR}/tone-control-${control}.stderr.txt" "${control_errors}")
  if(NOT control_result STREQUAL "1" OR NOT control_errors MATCHES "wrong_expectation: wav-${control}")
    message(FATAL_ERROR "Control --expect-wrong-${control} was not rejected: ${control_result}: ${control_output}${control_errors}")
  endif()
endforeach()

# A --wav capture that ends before the first pair collects no frames. It must
# keep the non-wav outcome (status ok, audio_valid false, exit 0), write no
# file, and not turn the empty audio descriptor into internal_error.
math(EXPR early_steps "${start}+100")
execute_process(COMMAND "${JW_CLI}" capture --profile 5 --content "${JW_TEST_DIR}/tone.jgd"
    --steps ${early_steps} --pad0 0 --pad1 0 --wav "${JW_TEST_DIR}/tone-empty.wav"
  RESULT_VARIABLE empty_result OUTPUT_VARIABLE empty_report ERROR_VARIABLE empty_errors TIMEOUT 10)
jw_write_receipt("${JW_TEST_DIR}/tone-empty-capture.json" "${empty_report}")
jw_write_receipt("${JW_TEST_DIR}/tone-empty-capture.stderr.txt" "${empty_errors}")
if(NOT empty_result STREQUAL "0")
  message(FATAL_ERROR "zero-frame wav capture failed: ${empty_result}; ${empty_errors}")
endif()
field("${empty_report}" status ok "zero-frame capture")
field("${empty_report}" audio_valid OFF "zero-frame capture")
field("${empty_report}" audio_frames 0 "zero-frame capture")
string(JSON wav_written ERROR_VARIABLE wav_written_error GET "${empty_report}" wav_written)
if(NOT wav_written_error)
  message(FATAL_ERROR "zero-frame capture reported wav_written")
endif()
if(EXISTS "${JW_TEST_DIR}/tone-empty.wav")
  message(FATAL_ERROR "zero-frame capture wrote a file")
endif()

# An option-looking token after --wav is a usage error, not a path.
execute_process(COMMAND "${JW_CLI}" capture --profile 5 --content "${JW_TEST_DIR}/tone.jgd"
    --steps ${steps} --pad0 0 --pad1 0 --wav --observe
  RESULT_VARIABLE usage_result OUTPUT_VARIABLE usage_report ERROR_VARIABLE usage_errors TIMEOUT 10)
if(NOT usage_result STREQUAL "2" OR NOT usage_report MATCHES "usage_error")
  message(FATAL_ERROR "--wav --observe was not a usage error: ${usage_result}; ${usage_report}${usage_errors}")
endif()

# The accumulated-stream cap. A divider-0 fixture yields at the first audio
# pair on every advance call, so the stream reaches JW_MAX_AUDIO_FRAMES
# (15,626) at about 111k steps. --steps 1000000 equals JW_MAX_WORK_STEPS, so
# admission passes and the stream cap in tools/headless.c is the path under
# test; above the cap the other limit_exceeded shape would prove nothing.
execute_process(COMMAND "${JW_CLI}" capture --profile 5 --content "${JW_TEST_DIR}/tone-div0.jgd"
    --steps 1000000 --pad0 0 --pad1 0 --wav "${JW_TEST_DIR}/tone-limit.wav"
  RESULT_VARIABLE limit_result OUTPUT_VARIABLE limit_report ERROR_VARIABLE limit_errors TIMEOUT 10)
jw_write_receipt("${JW_TEST_DIR}/tone-limit-capture.json" "${limit_report}")
jw_write_receipt("${JW_TEST_DIR}/tone-limit-capture.stderr.txt" "${limit_errors}")
jw_check_wav_limit("${limit_result}" "${limit_report}")
if(EXISTS "${JW_TEST_DIR}/tone-limit.wav")
  message(FATAL_ERROR "accumulated-stream limit capture wrote a file")
endif()

# The same checker must reject a report whose process exit is correct but a
# field is wrong, so each field predicate -- not the exit-code branch -- is the
# predicate proven to reject.
function(jw_probe_wav_rejected kind result json label)
  set(path "${JW_TEST_DIR}/probe-${label}.json")
  file(WRITE "${path}" "${json}")
  execute_process(COMMAND "${CMAKE_COMMAND}" "-DJW_WAV_PROBE_KIND=${kind}"
    "-DJW_WAV_PROBE_REPORT=${path}" "-DJW_PROCESS_RESULT=${result}"
    -P "${CMAKE_CURRENT_LIST_FILE}" RESULT_VARIABLE checked OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 5)
  if(NOT checked STREQUAL "1" OR NOT error MATCHES "wav status")
    message(FATAL_ERROR "Planted-wrong ${label} was not rejected by its field predicate: ${checked}: ${output}${error}")
  endif()
endfunction()

jw_probe_wav_rejected(limit 4
  "{\"status\":\"ok\",\"admitted\":true,\"executed\":true,\"wav_written\":false}" limit-status)
jw_probe_wav_rejected(limit 4
  "{\"status\":\"limit_exceeded\",\"admitted\":false,\"executed\":true,\"wav_written\":false}" limit-admitted)
jw_probe_wav_rejected(limit 4
  "{\"status\":\"limit_exceeded\",\"admitted\":true,\"executed\":false,\"wav_written\":false}" limit-executed)
jw_probe_wav_rejected(limit 4
  "{\"status\":\"limit_exceeded\",\"admitted\":true,\"executed\":true,\"wav_written\":true}" limit-wav-written)

# An existing directory as the --wav path makes write_wav's fopen("wb") fail.
# Use the 40-pair target: a larger one trips the stream cap before the write.
execute_process(COMMAND "${JW_CLI}" capture --profile 5 --content "${JW_TEST_DIR}/tone.jgd"
    --steps ${steps} --pad0 0 --pad1 0 --wav "${JW_TEST_DIR}"
  RESULT_VARIABLE io_result OUTPUT_VARIABLE io_report ERROR_VARIABLE io_errors TIMEOUT 10)
jw_write_receipt("${JW_TEST_DIR}/tone-io-capture.json" "${io_report}")
jw_write_receipt("${JW_TEST_DIR}/tone-io-capture.stderr.txt" "${io_errors}")
jw_check_wav_io("${io_result}" "${io_report}")

# Planted-wrong control for the io checker: correct exit, wrong status.
jw_probe_wav_rejected(io 3 "{\"status\":\"ok\"}" io-status)

# The cap boundary is exact. Divider 0 gives period 64 (64*(0+1)); after the
# 252-step guest setup the machine advances 9 system clocks per step and a
# development-profile advance yields at the first pair, so the 15,626th pair
# completes at step 111,371 and every budget through 111,377 still returns
# 15,626 frames. The 15,627th pair completes at step 111,378, the first budget
# that trips the cap. write_wav accepts exactly 15,626 frames because its guard
# is frames > cap.
# Last budget that still completes the capped stream:
execute_process(COMMAND "${JW_CLI}" capture --profile 5 --content "${JW_TEST_DIR}/tone-div0.jgd"
    --steps 111377 --pad0 0 --pad1 0 --wav "${JW_TEST_DIR}/tone-boundary.wav"
  RESULT_VARIABLE boundary_result OUTPUT_VARIABLE boundary_report ERROR_VARIABLE boundary_errors TIMEOUT 10)
jw_write_receipt("${JW_TEST_DIR}/tone-boundary-capture.json" "${boundary_report}")
jw_write_receipt("${JW_TEST_DIR}/tone-boundary-capture.stderr.txt" "${boundary_errors}")
if(NOT boundary_result STREQUAL "0")
  message(FATAL_ERROR "boundary capture failed: ${boundary_result}; ${boundary_errors}")
endif()
field("${boundary_report}" status ok "boundary capture")
field("${boundary_report}" audio_frames 15626 "boundary capture")
field("${boundary_report}" wav_written ON "boundary capture")

# First budget whose next pair exceeds JW_MAX_AUDIO_FRAMES:
execute_process(COMMAND "${JW_CLI}" capture --profile 5 --content "${JW_TEST_DIR}/tone-div0.jgd"
    --steps 111378 --pad0 0 --pad1 0 --wav "${JW_TEST_DIR}/tone-trip.wav"
  RESULT_VARIABLE trip_result OUTPUT_VARIABLE trip_report ERROR_VARIABLE trip_errors TIMEOUT 10)
jw_write_receipt("${JW_TEST_DIR}/tone-trip-capture.json" "${trip_report}")
jw_write_receipt("${JW_TEST_DIR}/tone-trip-capture.stderr.txt" "${trip_errors}")
jw_check_wav_limit("${trip_result}" "${trip_report}")
if(EXISTS "${JW_TEST_DIR}/tone-trip.wav")
  message(FATAL_ERROR "cap-trip capture wrote a file")
endif()
