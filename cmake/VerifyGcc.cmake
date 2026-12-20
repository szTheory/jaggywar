cmake_minimum_required(VERSION 3.20)
# Opt-in GNU C -Werror warning leg (CI-03, D-03, D-06).
#
# This script is deliberately standalone: cmake/Verify.cmake never invokes it,
# CMakeLists.txt registers no GCC test, and no CI job, cache, container or
# dependency is added. Run it directly or through JW_VERIFY_GCC=1 in the
# pre-push hook. The hosted portable leg remains the required GCC -Werror
# surface.
#
# A host without a real GNU C compiler is not a failure: the script prints a
# JW_GCC: marker and exits 0. JW_GCC_MUST_RUN=ON turns the same host into a
# hard failure, so the detection is provable.

get_filename_component(JW_SOURCE "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
# Accept both the documented environment form (JW_GCC_MUST_RUN=ON cmake -P ...)
# and the explicit -D form; the pre-push hook uses the environment.
if(NOT DEFINED JW_GCC_MUST_RUN AND DEFINED ENV{JW_GCC_MUST_RUN})
  set(JW_GCC_MUST_RUN "$ENV{JW_GCC_MUST_RUN}")
endif()
if(NOT DEFINED JW_GCC_MUST_RUN)
  set(JW_GCC_MUST_RUN OFF)
endif()
if(NOT DEFINED JW_GCC AND DEFINED ENV{JW_GCC})
  set(JW_GCC "$ENV{JW_GCC}")
endif()

# An explicit JW_GCC path wins; otherwise look for a program literally named
# gcc. On macOS that alias reports Apple clang, which must not count as GNU.
set(candidate "")
if(DEFINED JW_GCC AND NOT "${JW_GCC}" STREQUAL "")
  if(NOT EXISTS "${JW_GCC}" OR IS_DIRECTORY "${JW_GCC}")
    message(FATAL_ERROR "JW_GCC: explicit compiler is missing or irregular: ${JW_GCC}")
  endif()
  set(candidate "${JW_GCC}")
else()
  find_program(JW_GCC_CANDIDATE gcc)
  if(JW_GCC_CANDIDATE)
    set(candidate "${JW_GCC_CANDIDATE}")
  endif()
endif()

set(is_gnu OFF)
set(gnu_version "unknown")
if(candidate)
  execute_process(COMMAND "${candidate}" --version
    OUTPUT_VARIABLE version_output
    ERROR_VARIABLE version_error
    RESULT_VARIABLE version_result
    TIMEOUT 15)
  if(NOT version_result STREQUAL "0")
    message(FATAL_ERROR "JW_GCC: compiler version probe failed: ${candidate}")
  endif()
  # A real GNU C compiler identifies itself with the FSF or GCC string. Apple
  # clang's gcc alias reports "Apple clang" and does not match.
  if(version_output MATCHES "Free Software Foundation" OR version_output MATCHES "GCC")
    set(is_gnu ON)
    string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" gnu_version "${version_output}")
    if(NOT gnu_version)
      set(gnu_version "unknown")
    endif()
  endif()
endif()

if(NOT is_gnu)
  if(JW_GCC_MUST_RUN)
    message(FATAL_ERROR "JW_GCC: no GNU C compiler found (JW_GCC_MUST_RUN=ON)")
  endif()
  message(STATUS "JW_GCC: skipped (no GNU C compiler)")
  return()
endif()

# jw_c_target adds -Wall -Wextra -Wpedantic -Werror, so a clean build is the
# warning leg. The tree lives under build/ like the canonical gate's trees.
set(binary "${JW_SOURCE}/build/verify-gcc")
message(STATUS "JW_GCC: using ${candidate} (GNU C ${gnu_version})")
execute_process(
  COMMAND "${CMAKE_COMMAND}" -S "${JW_SOURCE}" -B "${binary}"
    -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON "-DCMAKE_C_COMPILER=${candidate}"
  RESULT_VARIABLE configure_result
  TIMEOUT 600)
if(NOT configure_result STREQUAL "0")
  message(FATAL_ERROR "JW_GCC: configure failed with GNU C ${gnu_version}")
endif()
execute_process(
  COMMAND "${CMAKE_COMMAND}" --build "${binary}" --parallel
  RESULT_VARIABLE build_result
  TIMEOUT 1800)
if(NOT build_result STREQUAL "0")
  message(FATAL_ERROR "JW_GCC: build failed with GNU C ${gnu_version}")
endif()
message(STATUS "JW_GCC: built with GNU C ${gnu_version}")
