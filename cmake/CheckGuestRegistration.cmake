cmake_minimum_required(VERSION 3.20)
# Preflight identity check for a development guest's registration. A fixture id
# must appear in every build, gate and verification list; seven of those points
# fail silently when omitted, so this check runs as a chained fixture setup
# before the guest rebuild. It reads the wiring files as text and exits 1 with
# JW_GUEST_REGISTRATION: <file> lacks <token> on the first miss.
#   JW_ROOT      repository root (required)
#   JW_GUEST_ID  fixture id, for example aerr_recovery (required)
if(NOT DEFINED JW_ROOT OR "${JW_ROOT}" STREQUAL "")
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: JW_ROOT is required")
endif()
if(NOT DEFINED JW_GUEST_ID OR "${JW_GUEST_ID}" STREQUAL "")
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: JW_GUEST_ID is required")
endif()
set(id "${JW_GUEST_ID}")
# The id names fixture paths that are include()d below, so it must be a plain
# token. The current callers pass literals, but the preflight is reusable.
if(NOT id MATCHES "^[a-z0-9_]+$")
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: unsupported fixture id")
endif()
get_filename_component(root "${JW_ROOT}" ABSOLUTE)

# Read a repository-relative regular file into a variable in the caller's scope.
function(jw_registration_file path out)
  if(NOT EXISTS "${root}/${path}" OR IS_DIRECTORY "${root}/${path}" OR IS_SYMLINK "${root}/${path}")
    message(FATAL_ERROR "JW_GUEST_REGISTRATION: ${path} lacks a regular file")
  endif()
  file(READ "${root}/${path}" text)
  set(${out} "${text}" PARENT_SCOPE)
endfunction()

# Require one token anywhere in a repository-relative regular file.
function(jw_registration_require path token)
  jw_registration_file("${path}" text)
  string(FIND "${text}" "${token}" found)
  if(found EQUAL -1)
    message(FATAL_ERROR "JW_GUEST_REGISTRATION: ${path} lacks ${token}")
  endif()
endfunction()

# Strip CMake line comments from text before any token scan. A commented-out
# row is not registered, so it must not satisfy the check; without this a row
# that has been commented out inside a list still passes. CMake bracket
# comments (#[[ ... ]] and #[=[ ... ]=]) are multi-line and are not stripped
# here, so their presence fails closed rather than letting a row hide inside
# one and pass the scan.
function(jw_registration_uncommented text out)
  string(FIND "${text}" "#[[" bracket_open)
  string(FIND "${text}" "#[=[" bracket_open_eq)
  if(NOT bracket_open EQUAL -1 OR NOT bracket_open_eq EQUAL -1)
    message(FATAL_ERROR "JW_GUEST_REGISTRATION: bracket comments are not supported by the registration scan")
  endif()
  string(REGEX REPLACE "#[^\n]*" "" stripped "${text}")
  set(${out} "${stripped}" PARENT_SCOPE)
endfunction()

# True when token appears in text as a whole token. The boundary classes treat
# '_' as part of a token, so jw_<id>_guest does not match inside
# jw_<id>_guest_rebuild; a substring scan would accept the longer row while the
# shorter one is unregistered.
function(jw_registration_has_token text token out)
  string(REGEX MATCH "(^|[^A-Za-z0-9_])${token}([^A-Za-z0-9_]|$)" found "${text}")
  if(found STREQUAL "")
    set(${out} FALSE PARENT_SCOPE)
  else()
    set(${out} TRUE PARENT_SCOPE)
  endif()
endfunction()

# Extract every statement that builds a named test list, whether it is the
# initial set(...) or a later list(APPEND ...). A whole-file scan is not
# enough: the row names also appear on their add_test lines, so deleting only
# the list entry would still pass. Scoping to these statements makes that
# deletion visible. Comments are stripped first so a commented-out row cannot
# satisfy the check.
function(jw_registration_list path name out)
  jw_registration_file("${path}" text)
  jw_registration_uncommented("${text}" text)
  string(REGEX MATCHALL "(set\\(${name}[^)]*\\)|list\\(APPEND ${name}[^)]*\\))" statements "${text}")
  string(JOIN "\n" region ${statements})
  set(${out} "${region}" PARENT_SCOPE)
endfunction()

# 1. CMakeLists.txt: every test row must be inside the JW_REQUIRED_TESTS list.
jw_registration_list("CMakeLists.txt" JW_REQUIRED_TESTS required_list)
foreach(row
    "jw_${id}_guest_rebuild"
    "jw_${id}_guest"
    "jw_${id}_neutral"
    "jw_${id}_controls"
    "jw_${id}_registration"
    "jw_${id}_registration_control")
  jw_registration_has_token("${required_list}" "${row}" row_present)
  if(NOT row_present)
    message(FATAL_ERROR "JW_GUEST_REGISTRATION: CMakeLists.txt lacks ${row}")
  endif()
endforeach()
# The headless row is registered in the file-route list, which only joins the
# required set on hosts with a file route. Require it inside that statement so a
# list-only deletion is visible even while its add_test line remains.
jw_registration_list("CMakeLists.txt" JW_FILE_ROUTE_TESTS file_route_list)
jw_registration_has_token("${file_route_list}" "jw_${id}_headless" headless_present)
if(NOT headless_present)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: CMakeLists.txt lacks jw_${id}_headless")
endif()
# The image fixture and the checker path have no list-line form, so they are
# required in the file itself.
jw_registration_file("CMakeLists.txt" cmake_text)
foreach(token "jw_${id}_image" "JW_GUEST_CHECKER_${id}" "jw-test-aerr-recovery")
  string(FIND "${cmake_text}" "${token}" found)
  if(found EQUAL -1)
    message(FATAL_ERROR "JW_GUEST_REGISTRATION: CMakeLists.txt lacks ${token}")
  endif()
endforeach()

# 2. cmake/Verify.cmake: the receipt-identity allow-list plus the guest loops.
# A bare loop count cannot tell the manifest-binding loop from the others, so
# anchor on the jw_guest_manifest call: it must sit inside a foreach(guest ...)
# loop (not after the loop has closed) whose header names the id. Then require
# the id inside every foreach(guest ...) loop so a row removed from any loop is
# still visible.
jw_registration_file("cmake/Verify.cmake" verify_text)
jw_registration_uncommented("${verify_text}" verify_text)
set(verify_allow_pattern [=[if\(NOT id MATCHES "\^[^"]*\$"\)]=])
string(REGEX MATCH "${verify_allow_pattern}" verify_allow "${verify_text}")
if(verify_allow STREQUAL "")
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: cmake/Verify.cmake lacks the guest identity allow-list")
endif()
string(FIND "${verify_allow}" "${id}" verify_allow_found)
if(verify_allow_found EQUAL -1)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: cmake/Verify.cmake lacks ${id} in the guest identity allow-list")
endif()
string(FIND "${verify_text}" "jw_guest_manifest(" binding_call REVERSE)
if(binding_call EQUAL -1)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: cmake/Verify.cmake lacks the guest manifest binding")
endif()
string(SUBSTRING "${verify_text}" 0 ${binding_call} before_binding)
string(FIND "${before_binding}" "foreach(guest " binding_loop_open REVERSE)
if(binding_loop_open EQUAL -1)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: cmake/Verify.cmake binds the manifest outside a guest loop")
endif()
string(SUBSTRING "${before_binding}" ${binding_loop_open} -1 binding_loop_rest)
string(FIND "${binding_loop_rest}" "endforeach" binding_loop_closed)
if(NOT binding_loop_closed EQUAL -1)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: cmake/Verify.cmake binds the manifest outside a guest loop")
endif()
string(FIND "${binding_loop_rest}" ")" binding_loop_end)
if(binding_loop_end EQUAL -1)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: cmake/Verify.cmake has a malformed guest loop")
endif()
string(SUBSTRING "${binding_loop_rest}" 0 ${binding_loop_end} binding_loop_header)
string(FIND "${binding_loop_header}" "${id}" binding_loop_found)
if(binding_loop_found EQUAL -1)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: cmake/Verify.cmake lacks ${id} in the guest manifest loop")
endif()
string(REGEX MATCHALL "foreach\\(guest [^)]*\\)" verify_loops "${verify_text}")
foreach(loop IN LISTS verify_loops)
  string(FIND "${loop}" "${id}" verify_loop_found)
  if(verify_loop_found EQUAL -1)
    message(FATAL_ERROR "JW_GUEST_REGISTRATION: cmake/Verify.cmake lacks ${id} in a guest loop")
  endif()
endforeach()

# 3. tests/TestVerification.cmake: the discovery guard and the binder loop.
# Strip comments first so a commented-out discovery guard no longer satisfies
# the check: its literal text would otherwise survive a raw scan while the
# guard no longer runs.
jw_registration_file("tests/TestVerification.cmake" verification_text)
jw_registration_uncommented("${verification_text}" verification_text)
foreach(token "^jw_${id}_" "${id}")
  string(FIND "${verification_text}" "${token}" verification_found)
  if(verification_found EQUAL -1)
    message(FATAL_ERROR "JW_GUEST_REGISTRATION: tests/TestVerification.cmake lacks ${token}")
  endif()
endforeach()

# 4. cmake/BuildDevelopmentGuest.cmake: the id is in the identity allow-list.
# Strip comments first so a commented-out allow-list line cannot satisfy it.
jw_registration_file("cmake/BuildDevelopmentGuest.cmake" recipe_text)
jw_registration_uncommented("${recipe_text}" recipe_text)
string(FIND "${recipe_text}" "JW_GUEST_ID MATCHES" allow_start)
if(allow_start EQUAL -1)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: cmake/BuildDevelopmentGuest.cmake lacks JW_GUEST_ID MATCHES")
endif()
string(SUBSTRING "${recipe_text}" ${allow_start} -1 allow_rest)
string(FIND "${allow_rest}" "\n" allow_end)
if(allow_end EQUAL -1)
  set(allow_line "${allow_rest}")
else()
  string(SUBSTRING "${allow_rest}" 0 ${allow_end} allow_line)
endif()
string(FIND "${allow_line}" "${id}" allow_found)
if(allow_found EQUAL -1)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: cmake/BuildDevelopmentGuest.cmake lacks ${id}")
endif()

# 5. The fixture spec names the id, profile 5 and existing source and hex inputs.
jw_registration_require("fixtures/development/${id}.cmake" "set(JW_GUEST_ID \"${id}\")")
jw_registration_require("fixtures/development/${id}.cmake" "set(JW_GUEST_PROFILE \"5\")")
include("${root}/fixtures/development/${id}.cmake")
foreach(relative "${JW_GUEST_SOURCE}" "${JW_GUEST_HEX}")
  if(NOT EXISTS "${root}/${relative}" OR IS_DIRECTORY "${root}/${relative}" OR IS_SYMLINK "${root}/${relative}")
    message(FATAL_ERROR "JW_GUEST_REGISTRATION: fixtures/development/${id}.cmake lacks ${relative}")
  endif()
endforeach()

# 6. The provenance digest matches the current recipe, so a recipe edit without a
# provenance update fails before any guest build.
jw_registration_require("fixtures/development/provenance.cmake" "JW_DEV_RECIPE_SHA256")
include("${root}/fixtures/development/provenance.cmake")
file(SHA256 "${root}/cmake/BuildDevelopmentGuest.cmake" recipe_sha)
if(NOT JW_DEV_RECIPE_SHA256 STREQUAL recipe_sha)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: fixtures/development/provenance.cmake lacks the current cmake/BuildDevelopmentGuest.cmake digest ${recipe_sha}")
endif()

message(STATUS "JW_GUEST_REGISTRATION: ${id} is registered")
