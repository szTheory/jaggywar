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

# Extract every list(APPEND JW_REQUIRED_TESTS ...) statement. A whole-file scan
# is not enough: the row names also appear on their add_test lines, so deleting
# only the list entry would still pass. Scoping to these statements makes that
# deletion visible.
function(jw_registration_required_list path out)
  jw_registration_file("${path}" text)
  string(REGEX MATCHALL "list\\(APPEND JW_REQUIRED_TESTS[^)]*\\)" statements "${text}")
  string(JOIN "\n" region ${statements})
  set(${out} "${region}" PARENT_SCOPE)
endfunction()

# 1. CMakeLists.txt: every test row must be inside the JW_REQUIRED_TESTS list.
jw_registration_required_list("CMakeLists.txt" required_list)
foreach(row
    "jw_${id}_guest_rebuild"
    "jw_${id}_guest"
    "jw_${id}_neutral"
    "jw_${id}_controls"
    "jw_${id}_registration"
    "jw_${id}_registration_control")
  string(FIND "${required_list}" "${row}" found)
  if(found EQUAL -1)
    message(FATAL_ERROR "JW_GUEST_REGISTRATION: CMakeLists.txt lacks ${row}")
  endif()
endforeach()
# The headless row is registered in the file-route list, which only joins the
# required set on hosts with a file route. Require it inside that statement so a
# list-only deletion is visible even while its add_test line remains.
function(jw_registration_file_route_list path out)
  jw_registration_file("${path}" text)
  string(REGEX MATCHALL "list\\(APPEND JW_FILE_ROUTE_TESTS[^)]*\\)" statements "${text}")
  string(JOIN "\n" region ${statements})
  set(${out} "${region}" PARENT_SCOPE)
endfunction()
jw_registration_file_route_list("CMakeLists.txt" file_route_list)
string(FIND "${file_route_list}" "jw_${id}_headless" found)
if(found EQUAL -1)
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

# 2. cmake/Verify.cmake: the receipt-identity regex plus the three guest loops.
jw_registration_file("cmake/Verify.cmake" verify_text)
string(REGEX MATCHALL "${id}" verify_matches "${verify_text}")
list(LENGTH verify_matches verify_count)
if(verify_count LESS 4)
  message(FATAL_ERROR "JW_GUEST_REGISTRATION: cmake/Verify.cmake lacks ${id}")
endif()

# 3. tests/TestVerification.cmake: the discovery guard and the binder loop.
jw_registration_require("tests/TestVerification.cmake" "^jw_${id}_")
jw_registration_require("tests/TestVerification.cmake" "${id}")

# 4. cmake/BuildDevelopmentGuest.cmake: the id is in the identity allow-list.
jw_registration_file("cmake/BuildDevelopmentGuest.cmake" recipe_text)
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
