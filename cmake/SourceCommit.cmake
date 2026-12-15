cmake_minimum_required(VERSION 3.20)
# Return HEAD of the repository at <source> as exactly 40 lowercase hex digits,
# or the word "unknown". CMake regular expressions have no {n} repeat count, so
# the length is checked separately. Nothing else can reach a compile definition
# or a JSON value through this function.
function(jw_source_commit source out)
  set(commit unknown)
  execute_process(COMMAND git -C "${source}" rev-parse --verify HEAD
    RESULT_VARIABLE status OUTPUT_VARIABLE text ERROR_QUIET TIMEOUT 5)
  if(status STREQUAL "0")
    string(STRIP "${text}" text)
    string(LENGTH "${text}" length)
    if(text MATCHES "^[0-9a-f]+$" AND length EQUAL 40)
      set(commit "${text}")
    endif()
  endif()
  set(${out} "${commit}" PARENT_SCOPE)
endfunction()
