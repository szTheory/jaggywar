cmake_minimum_required(VERSION 3.20)
# Mutation controls for cmake/CheckGuestRegistration.cmake.
#   JW_ROOT      repository root (required)
#   JW_TEST_DIR  scratch directory for the copied trees (required)
# Each control copies the wiring files into a scratch root, changes one thing,
# and requires the real preflight to exit 1 with the JW_GUEST_REGISTRATION:
# marker naming the changed file. A control that does not change its input
# fails here. The list-only case removes the row from the JW_REQUIRED_TESTS
# statement while leaving its add_test line intact, so a whole-file token scan
# would not catch it.
if(NOT DEFINED JW_ROOT OR "${JW_ROOT}" STREQUAL "")
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: JW_ROOT is required")
endif()
if(NOT DEFINED JW_TEST_DIR OR "${JW_TEST_DIR}" STREQUAL "")
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: JW_TEST_DIR is required")
endif()
set(id aerr_recovery)
set(preflight "${JW_ROOT}/cmake/CheckGuestRegistration.cmake")

# Copy the wiring files into a scratch root preserving their relative paths.
function(stage_tree name out)
  set(root "${JW_TEST_DIR}/aerr-registration/${name}")
  file(REMOVE_RECURSE "${root}")
  file(MAKE_DIRECTORY "${root}/cmake" "${root}/tests" "${root}/fixtures/development")
  file(COPY "${JW_ROOT}/CMakeLists.txt" DESTINATION "${root}")
  foreach(file cmake/BuildDevelopmentGuest.cmake cmake/Verify.cmake)
    file(COPY "${JW_ROOT}/${file}" DESTINATION "${root}/cmake")
  endforeach()
  file(COPY "${JW_ROOT}/tests/TestVerification.cmake" DESTINATION "${root}/tests")
  foreach(file provenance.cmake aerr_recovery.cmake aerr_recovery.s aerr_recovery.hex)
    file(COPY "${JW_ROOT}/fixtures/development/${file}" DESTINATION "${root}/fixtures/development")
  endforeach()
  set(${out} "${root}" PARENT_SCOPE)
endfunction()

# Run the real preflight against a scratch root and require an exit code.
function(run_preflight root expected_result out)
  execute_process(COMMAND "${CMAKE_COMMAND}" "-DJW_ROOT=${root}" "-DJW_GUEST_ID=${id}"
    -P "${preflight}" RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
  set(${out} "${output}${errors}" PARENT_SCOPE)
  if(NOT result STREQUAL "${expected_result}")
    message(FATAL_ERROR "JW_GUEST_REGISTRATION: preflight exited ${result}, expected ${expected_result}: ${output}${errors}")
  endif()
endfunction()

# Require exit 1 with the marker and the expected file text.
function(require_failure root marker)
  run_preflight("${root}" 1 text)
  string(REGEX REPLACE "[ \n\t]+" " " text "${text}")
  string(FIND "${text}" "JW_GUEST_REGISTRATION:" marker_found)
  string(FIND "${text}" "${marker}" reason_found)
  if(marker_found EQUAL -1 OR reason_found EQUAL -1)
    message(FATAL_ERROR "JW_GUEST_REGISTRATION: control failed without '${marker}': ${text}")
  endif()
endfunction()

# The unmodified copy must pass and print the success line.
stage_tree(base root)
run_preflight("${root}" 0 text)
string(FIND "${text}" "JW_GUEST_REGISTRATION: ${id} is registered" registered)
if(registered EQUAL -1)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: control did not observe the success line: ${text}")
endif()

# 1. Remove jw_<id>_guest_rebuild from the JW_REQUIRED_TESTS statement only,
# leaving its add_test line intact.
function(remove_from_required_list root)
  set(path "${root}/CMakeLists.txt")
  file(READ "${path}" before)
  string(REGEX MATCHALL "list\\(APPEND JW_REQUIRED_TESTS[^)]*\\)" statements "${before}")
  set(found_statement "")
  foreach(statement IN LISTS statements)
    string(FIND "${statement}" "jw_${id}_guest_rebuild" hit)
    if(NOT hit EQUAL -1)
      set(found_statement "${statement}")
      break()
    endif()
  endforeach()
  if(found_statement STREQUAL "")
    message(FATAL_ERROR "JW_GUEST_REGISTRATION: control setup found no JW_REQUIRED_TESTS list containing jw_${id}_guest_rebuild")
  endif()
  string(REPLACE "jw_${id}_guest_rebuild" "" fixed_statement "${found_statement}")
  string(REPLACE "${found_statement}" "${fixed_statement}" after "${before}")
  if(after STREQUAL before)
    message(FATAL_ERROR "JW_GUEST_REGISTRATION: control did not change CMakeLists.txt")
  endif()
  string(FIND "${after}" "add_test(NAME jw_${id}_guest_rebuild" still_add_test)
  if(still_add_test EQUAL -1)
    message(FATAL_ERROR "JW_GUEST_REGISTRATION: control removed the add_test line instead of the list entry")
  endif()
  file(WRITE "${path}" "${after}")
endfunction()
stage_tree(list-deletion root)
remove_from_required_list("${root}")
require_failure("${root}" "CMakeLists.txt lacks jw_${id}_guest_rebuild")

# 2. Remove one aerr_recovery occurrence from cmake/Verify.cmake so only three
# remain, below the required four.
stage_tree(verify-deletion root)
set(path "${root}/cmake/Verify.cmake")
file(READ "${path}" before)
string(FIND "${before}" "${id}" start)
if(start EQUAL -1)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: control found no ${id} in cmake/Verify.cmake")
endif()
string(SUBSTRING "${before}" 0 ${start} head)
string(LENGTH "${id}" id_length)
math(EXPR after_start "${start} + ${id_length}")
string(SUBSTRING "${before}" ${after_start} -1 tail)
set(after "${head}${tail}")
if(after STREQUAL before)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: control did not change cmake/Verify.cmake")
endif()
string(REGEX MATCHALL "${id}" remaining "${after}")
list(LENGTH remaining remaining_count)
if(NOT remaining_count EQUAL 3)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: control expected three remaining ${id} occurrences, found ${remaining_count}")
endif()
file(WRITE "${path}" "${after}")
require_failure("${root}" "cmake/Verify.cmake lacks ${id}")

# 3. Remove the discovery-guard token from tests/TestVerification.cmake.
stage_tree(discovery-deletion root)
set(path "${root}/tests/TestVerification.cmake")
file(READ "${path}" before)
string(REPLACE "jw_${id}_" "" after "${before}")
if(after STREQUAL before)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: control did not change tests/TestVerification.cmake")
endif()
file(WRITE "${path}" "${after}")
require_failure("${root}" "tests/TestVerification.cmake lacks ^jw_${id}_")

# 4. Remove the id from the recipe's identity allow-list.
stage_tree(allow-list-deletion root)
set(path "${root}/cmake/BuildDevelopmentGuest.cmake")
file(READ "${path}" before)
string(REPLACE "${id}" "" after "${before}")
if(after STREQUAL before)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: control did not change cmake/BuildDevelopmentGuest.cmake")
endif()
file(WRITE "${path}" "${after}")
require_failure("${root}" "cmake/BuildDevelopmentGuest.cmake lacks ${id}")

# 5. Append to the recipe without updating the copied provenance, so the digest
# check fails before any guest build.
stage_tree(recipe-digest-drift root)
set(path "${root}/cmake/BuildDevelopmentGuest.cmake")
file(APPEND "${path}" "\n# registration-control mutation\n")
require_failure("${root}" "fixtures/development/provenance.cmake lacks")

# 6. Remove the headless file-route token from the copied CMakeLists.txt, so the
# headless row is no longer registered on hosts with a file route.
stage_tree(headless-deletion root)
set(path "${root}/CMakeLists.txt")
file(READ "${path}" before)
string(REPLACE "jw_${id}_headless" "" after "${before}")
if(after STREQUAL before)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: control did not change CMakeLists.txt")
endif()
file(WRITE "${path}" "${after}")
require_failure("${root}" "CMakeLists.txt lacks jw_${id}_headless")

message(STATUS "JW_GUEST_REGISTRATION: ${id} mutation controls ran")
