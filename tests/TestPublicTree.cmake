cmake_minimum_required(VERSION 3.20)
# Runs tools/check-public-tree on a scratch repository with planted failures.
#   JW_SOURCE_DIR  repository root
#   JW_TEST_DIR    fresh scratch directory
if(NOT JW_SOURCE_DIR OR NOT JW_TEST_DIR)
  message(FATAL_ERROR "public tree: JW_SOURCE_DIR and JW_TEST_DIR are required")
endif()
find_program(JW_GIT git REQUIRED)
find_program(JW_SH sh REQUIRED)
file(REMOVE_RECURSE "${JW_TEST_DIR}")
set(repo "${JW_TEST_DIR}/repo")
file(MAKE_DIRECTORY "${repo}")

function(git directory)
  execute_process(COMMAND "${JW_GIT}" -C "${directory}" -c user.name=test -c user.email=test@example.invalid
    -c commit.gpgsign=false -c core.hooksPath=no-hooks ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 10)
  if(NOT result STREQUAL "0")
    message(FATAL_ERROR "public tree: git ${ARGN}: ${result}: ${output}${errors}")
  endif()
endfunction()

# expected is the exit code; a failure must also print the reason.
function(check directory expected reason)
  execute_process(COMMAND "${JW_SH}" "${JW_SOURCE_DIR}/tools/check-public-tree" ${ARGN}
    WORKING_DIRECTORY "${directory}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 10)
  if(NOT result STREQUAL "${expected}" OR NOT errors MATCHES "${reason}")
    message(FATAL_ERROR "public tree: check ${ARGN} gave ${result}, wanted ${expected} '${reason}': ${output}${errors}")
  endif()
endfunction()

git("${repo}" init -q)
file(WRITE "${repo}/readme" "https://example.invalid/home/page\n")
git("${repo}" add readme)
git("${repo}" commit -q -m clean)
check("${repo}" 0 "^$")
check("${repo}" 0 "^$" --history)

# A private path that was committed and then removed stays in history.
file(WRITE "${repo}/.planning/note" "private\n")
git("${repo}" add -f .planning/note)
check("${repo}" 1 "Public tree contains private")
git("${repo}" commit -q -m planted)
git("${repo}" rm -q -r .planning)
git("${repo}" commit -q -m removed)
check("${repo}" 0 "^$")
check("${repo}" 1 "Public history holds" --history)

# A shallow clone hides that commit, so it must not pass.
file(TO_CMAKE_PATH "${repo}" url)
git("${JW_TEST_DIR}" clone -q --depth 1 "file://${url}" shallow)
check("${JW_TEST_DIR}/shallow" 1 "full-depth clone" --history)

# An unlisted binary fails even though it is small: the allowlist is exact-path.
file(MAKE_DIRECTORY "${repo}/planted")
file(COPY "${JW_SOURCE_DIR}/tests/data/m68000-movem.bin" DESTINATION "${repo}/planted")
git("${repo}" add planted/m68000-movem.bin)
check("${repo}" 1 "unlisted binary file")
git("${repo}" rm -q -f -- planted/m68000-movem.bin)

# Home paths are assembled here so this file does not hold one.
set(root "/")
set(users "Users")
foreach(path "${root}${users}/someone" "${root}home/someone" "C:\\${users}\\someone")
  file(WRITE "${repo}/notes" "see ${path}\n")
  git("${repo}" add notes)
  check("${repo}" 1 "absolute home path")
endforeach()
