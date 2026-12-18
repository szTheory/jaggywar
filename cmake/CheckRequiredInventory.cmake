cmake_minimum_required(VERSION 3.20)
# The required test inventory may grow; a name that disappears from it is a
# deliberate change, so a pull request that drops one fails here instead of
# passing a smaller gate. The configured required names at JW_BASE are compared
# with those at JW_SOURCE. Both trees configure with the same options, so a
# difference comes from the source and not from the configuration.
if(NOT DEFINED JW_SOURCE OR NOT DEFINED JW_BASE)
  message(FATAL_ERROR "required inventory: JW_SOURCE and JW_BASE are required")
endif()

# The work directory sits under the ignored build tree, so nothing here can be
# committed. The worktree is removed before any early exit below.
set(work "${JW_SOURCE}/build/required-inventory")
file(REMOVE_RECURSE "${work}")
file(MAKE_DIRECTORY "${work}")
set(base_tree "${work}/base")
execute_process(COMMAND git -C "${JW_SOURCE}" worktree add --detach "${base_tree}" "${JW_BASE}"
  RESULT_VARIABLE added OUTPUT_VARIABLE output ERROR_VARIABLE errors)
if(NOT added STREQUAL "0")
  file(REMOVE_RECURSE "${work}")
  message(FATAL_ERROR "required inventory: cannot check out ${JW_BASE}: ${errors}")
endif()

foreach(tree head base)
  if(tree STREQUAL "head")
    set(source "${JW_SOURCE}")
  else()
    set(source "${base_tree}")
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" -S "${source}" -B "${work}/${tree}-build"
    -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
    RESULT_VARIABLE configured OUTPUT_VARIABLE output ERROR_VARIABLE errors)
  if(NOT configured STREQUAL "0")
    execute_process(COMMAND git -C "${JW_SOURCE}" worktree remove --force "${base_tree}")
    file(REMOVE_RECURSE "${work}")
    message(FATAL_ERROR "required inventory: the ${tree} tree did not configure: ${errors}")
  endif()
  if(NOT EXISTS "${work}/${tree}-build/RequiredTests.cmake")
    execute_process(COMMAND git -C "${JW_SOURCE}" worktree remove --force "${base_tree}")
    file(REMOVE_RECURSE "${work}")
    message(FATAL_ERROR "required inventory: the ${tree} tree generated no required test list")
  endif()
endforeach()

# include() sets its variables in the calling scope, so each list stays separate.
function(jw_required_names manifest out)
  include("${manifest}")
  set(${out} "${JW_REQUIRED_TESTS}" PARENT_SCOPE)
endfunction()
jw_required_names("${work}/base-build/RequiredTests.cmake" base_names)
jw_required_names("${work}/head-build/RequiredTests.cmake" head_names)

execute_process(COMMAND git -C "${JW_SOURCE}" worktree remove --force "${base_tree}")
file(REMOVE_RECURSE "${work}")

set(missing "")
foreach(name IN LISTS base_names)
  if(NOT name IN_LIST head_names)
    list(APPEND missing "${name}")
  endif()
endforeach()
set(added "")
foreach(name IN LISTS head_names)
  if(NOT name IN_LIST base_names)
    list(APPEND added "${name}")
  endif()
endforeach()

list(LENGTH base_names base_count)
list(LENGTH head_names head_count)
if(added)
  string(JOIN ", " joined ${added})
  message(STATUS "Required tests added since ${JW_BASE}: ${joined}")
endif()
if(missing)
  string(JOIN ", " joined ${missing})
  message(FATAL_ERROR
    "required inventory: ${joined} left the required set since ${JW_BASE} "
    "(${base_count} to ${head_count} names). Removing a required test is a "
    "deliberate change; restore it or say why in the pull request.")
endif()
message(STATUS "Required tests: ${head_count} names, none removed since ${JW_BASE}")
