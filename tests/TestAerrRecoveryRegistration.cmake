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

# 2. Comment out jw_<id>_guest_rebuild inside the JW_REQUIRED_TESTS statement,
# keeping the statement parseable and the add_test line intact. The row is no
# longer registered even though its text is still in the file, so a
# comment-blind scan would pass and this must fail.
function(comment_out_required_row root)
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
  # End the comment at an inserted newline so the remaining rows and the
  # closing paren stay live; the row itself is now only a comment.
  string(REPLACE "jw_${id}_guest_rebuild" "# jw_${id}_guest_rebuild\n  " fixed_statement "${found_statement}")
  if(fixed_statement STREQUAL found_statement)
    message(FATAL_ERROR "JW_GUEST_REGISTRATION: control did not comment out the row")
  endif()
  string(REPLACE "${found_statement}" "${fixed_statement}" after "${before}")
  if(after STREQUAL before)
    message(FATAL_ERROR "JW_GUEST_REGISTRATION: control did not change CMakeLists.txt")
  endif()
  string(FIND "${after}" "add_test(NAME jw_${id}_guest_rebuild" still_add_test)
  if(still_add_test EQUAL -1)
    message(FATAL_ERROR "JW_GUEST_REGISTRATION: control removed the add_test line instead of commenting the list entry")
  endif()
  file(WRITE "${path}" "${after}")
endfunction()
stage_tree(commented-row root)
comment_out_required_row("${root}")
require_failure("${root}" "CMakeLists.txt lacks jw_${id}_guest_rebuild")

# 3. Remove aerr_recovery from the identity allow-list in cmake/Verify.cmake.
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
require_failure("${root}" "cmake/Verify.cmake lacks ${id} in the guest identity allow-list")

# 4. Remove aerr_recovery from one guest loop in cmake/Verify.cmake and add a
# comment carrying the id, so the raw occurrence count stays at four. A
# count-only check would pass; the loop no longer binds the guest, so the
# structural check must fail.
stage_tree(verify-loop-deletion root)
set(path "${root}/cmake/Verify.cmake")
file(READ "${path}" before)
set(full_loop "foreach(guest timed catch menu_input colorcard bitmap320 exceptions arith_ea dsp_lifecycle development ${id})")
set(short_loop "foreach(guest timed catch menu_input colorcard bitmap320 exceptions arith_ea dsp_lifecycle development)")
string(REPLACE "${full_loop}" "${short_loop}" after "${before}")
if(after STREQUAL before)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: control found no guest loop with ${id} to shorten")
endif()
string(APPEND after "\n# ${id} placeholder\n")
string(REGEX MATCHALL "${id}" remaining "${after}")
list(LENGTH remaining remaining_count)
if(NOT remaining_count EQUAL 4)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: control expected four raw ${id} occurrences, found ${remaining_count}")
endif()
file(WRITE "${path}" "${after}")
require_failure("${root}" "cmake/Verify.cmake lacks ${id} in a guest loop")

# 5. Remove the discovery-guard token from tests/TestVerification.cmake.
stage_tree(discovery-deletion root)
set(path "${root}/tests/TestVerification.cmake")
file(READ "${path}" before)
string(REPLACE "jw_${id}_" "" after "${before}")
if(after STREQUAL before)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: control did not change tests/TestVerification.cmake")
endif()
file(WRITE "${path}" "${after}")
require_failure("${root}" "tests/TestVerification.cmake lacks ^jw_${id}_")

# 6. Remove the id from the recipe's identity allow-list.
stage_tree(allow-list-deletion root)
set(path "${root}/cmake/BuildDevelopmentGuest.cmake")
file(READ "${path}" before)
string(REPLACE "${id}" "" after "${before}")
if(after STREQUAL before)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: control did not change cmake/BuildDevelopmentGuest.cmake")
endif()
file(WRITE "${path}" "${after}")
require_failure("${root}" "cmake/BuildDevelopmentGuest.cmake lacks ${id}")

# 7. Append to the recipe without updating the copied provenance, so the digest
# check fails before any guest build.
stage_tree(recipe-digest-drift root)
set(path "${root}/cmake/BuildDevelopmentGuest.cmake")
file(APPEND "${path}" "\n# registration-control mutation\n")
require_failure("${root}" "fixtures/development/provenance.cmake lacks")

# 8. Remove jw_<id>_headless from the JW_FILE_ROUTE_TESTS statement only,
# leaving its add_test line intact. A whole-file token scan would still see the
# add_test name, so only statement scoping catches this.
stage_tree(headless-list-deletion root)
set(path "${root}/CMakeLists.txt")
file(READ "${path}" before)
string(REGEX MATCHALL "list\\(APPEND JW_FILE_ROUTE_TESTS[^)]*\\)" statements "${before}")
set(found_statement "")
foreach(statement IN LISTS statements)
  string(FIND "${statement}" "jw_${id}_headless" hit)
  if(NOT hit EQUAL -1)
    set(found_statement "${statement}")
    break()
  endif()
endforeach()
if(found_statement STREQUAL "")
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: control setup found no JW_FILE_ROUTE_TESTS list containing jw_${id}_headless")
endif()
string(REPLACE " jw_${id}_headless" "" fixed_statement "${found_statement}")
if(fixed_statement STREQUAL found_statement)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: control did not change the JW_FILE_ROUTE_TESTS statement")
endif()
string(REPLACE "${found_statement}" "${fixed_statement}" after "${before}")
if(after STREQUAL before)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: control did not change CMakeLists.txt")
endif()
string(FIND "${after}" "add_test(NAME jw_${id}_headless" still_add_test)
if(still_add_test EQUAL -1)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: control removed the add_test line instead of the list entry")
endif()
file(WRITE "${path}" "${after}")
require_failure("${root}" "CMakeLists.txt lacks jw_${id}_headless")

# Remove one row from the JW_REQUIRED_TESTS statement only, leaving the longer
# row it prefixes (for example _guest inside _guest_rebuild) and the add_test
# line intact. A substring scan would still see the row; a whole-token scan
# must reject it.
function(remove_required_row root row)
  set(path "${root}/CMakeLists.txt")
  file(READ "${path}" before)
  string(REGEX MATCHALL "list\\(APPEND JW_REQUIRED_TESTS[^)]*\\)" statements "${before}")
  set(found_statement "")
  foreach(statement IN LISTS statements)
    string(FIND "${statement}" " ${row} " hit)
    if(NOT hit EQUAL -1)
      set(found_statement "${statement}")
      break()
    endif()
  endforeach()
  if(found_statement STREQUAL "")
    message(FATAL_ERROR "JW_GUEST_REGISTRATION: control setup found no JW_REQUIRED_TESTS list containing ${row}")
  endif()
  string(REPLACE " ${row} " " " fixed_statement "${found_statement}")
  if(fixed_statement STREQUAL found_statement)
    message(FATAL_ERROR "JW_GUEST_REGISTRATION: control did not remove ${row} from the list")
  endif()
  string(REPLACE "${found_statement}" "${fixed_statement}" after "${before}")
  if(after STREQUAL before)
    message(FATAL_ERROR "JW_GUEST_REGISTRATION: control did not change CMakeLists.txt")
  endif()
  string(FIND "${after}" "add_test(NAME ${row} " still_add_test)
  if(still_add_test EQUAL -1)
    message(FATAL_ERROR "JW_GUEST_REGISTRATION: control removed the add_test line instead of the list entry")
  endif()
  file(WRITE "${path}" "${after}")
endfunction()

# 9. Remove the standalone jw_<id>_guest row while leaving jw_<id>_guest_rebuild
# and the add_test line intact. A substring scan accepts the longer row for the
# shorter one; the whole-token scan must reject this.
stage_tree(guest-prefix-deletion root)
remove_required_row("${root}" "jw_${id}_guest")
require_failure("${root}" "CMakeLists.txt lacks jw_${id}_guest")

# 10. Same for the preflight row: remove jw_<id>_registration while leaving
# jw_<id>_registration_control in place.
stage_tree(registration-prefix-deletion root)
remove_required_row("${root}" "jw_${id}_registration")
require_failure("${root}" "CMakeLists.txt lacks jw_${id}_registration")

# 11. Comment a required row out with a multi-line bracket comment (#[[ ... ]]),
# keeping the row on its own line so a line-only stripper leaves it in place.
# CMake block comments are not stripped by the scan, so the scan fails closed
# rather than letting the row hide inside the comment.
stage_tree(bracket-comment root)
set(path "${root}/CMakeLists.txt")
file(READ "${path}" before)
string(REGEX MATCHALL "list\\(APPEND JW_REQUIRED_TESTS[^)]*\\)" statements "${before}")
set(found_statement "")
foreach(statement IN LISTS statements)
  string(FIND "${statement}" " jw_${id}_guest_rebuild " hit)
  if(NOT hit EQUAL -1)
    set(found_statement "${statement}")
    break()
  endif()
endforeach()
if(found_statement STREQUAL "")
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: control setup found no JW_REQUIRED_TESTS list containing jw_${id}_guest_rebuild")
endif()
string(REPLACE " jw_${id}_guest_rebuild " "\n#[[ row commented out\n  jw_${id}_guest_rebuild\n  ]]\n  " fixed_statement "${found_statement}")
if(fixed_statement STREQUAL found_statement)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: control did not bracket-comment the row")
endif()
string(REPLACE "${found_statement}" "${fixed_statement}" after "${before}")
file(WRITE "${path}" "${after}")
require_failure("${root}" "bracket comments are not supported by the registration scan")

# 12. Comment out the discovery guard in tests/TestVerification.cmake. Its text
# survives a raw scan but the guard no longer runs; the scan strips comments
# first, so it must reject this.
stage_tree(commented-discovery-guard root)
set(path "${root}/tests/TestVerification.cmake")
file(READ "${path}" before)
string(REPLACE "if(name MATCHES \"^jw_installed_" "# if(name MATCHES \"^jw_installed_" after "${before}")
if(after STREQUAL before)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: control did not comment out the discovery guard")
endif()
file(WRITE "${path}" "${after}")
require_failure("${root}" "tests/TestVerification.cmake lacks ^jw_${id}_")

message(STATUS "JW_GUEST_REGISTRATION: ${id} mutation controls ran")
