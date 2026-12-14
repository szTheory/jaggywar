cmake_minimum_required(VERSION 3.20)
# Refusal controls for the wrapper's --profile option and the recipe's
# JW_GUEST_PROFILE value.
foreach(required JW_WRAP_GUEST JW_SOURCE_DIR JW_TEST_DIR)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "Wrapper controls are missing ${required}")
  endif()
endforeach()
set(fixtures "${JW_SOURCE_DIR}/fixtures/development")
set(hex "${fixtures}/bitmap320.hex")
file(REMOVE_RECURSE "${JW_TEST_DIR}")
file(MAKE_DIRECTORY "${JW_TEST_DIR}/accepted" "${JW_TEST_DIR}/refused")

# Positive controls: the refusals below are about the option, not the inputs,
# and each accepted value reaches the header at bytes 8..11.
function(accept name profile)
  set(image "${JW_TEST_DIR}/accepted/${name}.jgd")
  execute_process(COMMAND "${JW_WRAP_GUEST}" ${ARGN} WORKING_DIRECTORY "${JW_TEST_DIR}/accepted"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 5)
  if(NOT result STREQUAL "0" OR NOT EXISTS "${image}")
    message(FATAL_ERROR "Wrapper refused ${name}: ${result}\n${output}${errors}")
  endif()
  file(READ "${image}" header OFFSET 8 LIMIT 4 HEX)
  if(NOT header STREQUAL "0000000${profile}")
    message(FATAL_ERROR "Wrapper wrote profile ${header} for ${name}, wanted ${profile}")
  endif()
endfunction()
accept(default 2 --emit-hex "${hex}" default.jgd guest.raw)
accept(two 2 --emit-hex "${hex}" two.jgd --profile 2)
accept(three 3 --emit-hex "${hex}" three.jgd --profile 3)
accept(wrapped 3 --wrap guest.raw wrapped.jgd --profile 3)

# A refusal is a usage error that leaves no file of any name behind.
set(raw "${JW_TEST_DIR}/accepted/guest.raw")
function(refuse)
  execute_process(COMMAND "${JW_WRAP_GUEST}" ${ARGN} WORKING_DIRECTORY "${JW_TEST_DIR}/refused"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 5)
  file(GLOB written "${JW_TEST_DIR}/refused/*")
  if(NOT result STREQUAL "2" OR NOT errors MATCHES "usage:" OR written)
    message(FATAL_ERROR "Wrapper did not refuse '${ARGN}': result=${result}; files=${written}\n${output}${errors}")
  endif()
endfunction()
foreach(value 1 4)
  refuse(--emit-hex "${hex}" out.jgd --profile ${value})
  refuse(--wrap "${raw}" out.jgd --profile ${value})
endforeach()
foreach(option --profile --profile=3)
  refuse(--emit-hex "${hex}" out.jgd ${option})
  refuse(--emit-hex "${hex}" ${option})
  refuse(--wrap "${raw}" ${option})
  refuse(--emit-recorded ${option})
endforeach()
refuse(--emit-recorded out.jgd --profile 3)

# The recipe includes a spec as repository code, so the illegal value needs a
# contained spec in a scratch source tree.
set(tree "${JW_TEST_DIR}/tree")
file(COPY "${fixtures}/bitmap320.s" "${fixtures}/bitmap320.hex" "${fixtures}/layout.ld"
  "${fixtures}/provenance.cmake" DESTINATION "${tree}/fixtures/development")
file(READ "${fixtures}/bitmap320.cmake" spec)
string(REPLACE "set(JW_GUEST_PROFILE \"3\")" "set(JW_GUEST_PROFILE \"4\")" illegal "${spec}")
if(illegal STREQUAL spec)
  message(FATAL_ERROR "Recipe control setup did not change JW_GUEST_PROFILE")
endif()
file(WRITE "${tree}/fixtures/development/bitmap320.cmake" "${illegal}")
execute_process(COMMAND "${CMAKE_COMMAND}" "-DJW_SOURCE_DIR=${tree}" "-DJW_BINARY_DIR=${tree}/build"
  -DJW_DEVELOPMENT_REBUILD=OFF "-DJW_GUEST_SPEC=${tree}/fixtures/development/bitmap320.cmake"
  "-DJW_GUEST_CHECKER=${JW_WRAP_GUEST}" "-DJW_WRAP_GUEST=${JW_WRAP_GUEST}"
  -P "${JW_SOURCE_DIR}/cmake/BuildDevelopmentGuest.cmake"
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 10)
if(NOT result STREQUAL "1" OR NOT errors MATCHES "unsupported JW_GUEST_PROFILE")
  message(FATAL_ERROR "Recipe did not refuse JW_GUEST_PROFILE 4: ${result}\n${output}${errors}")
endif()
