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

# The same binary at its allowlisted path passes, proving the list is read.
file(MAKE_DIRECTORY "${repo}/tests/data")
file(COPY "${JW_SOURCE_DIR}/tests/data/m68000-movem.bin" DESTINATION "${repo}/tests/data")
git("${repo}" add tests/data/m68000-movem.bin)
check("${repo}" 0 "^$")

# An oversized text file fails the size limit.
string(REPEAT "x" 1048577 padding)
file(WRITE "${repo}/planted/oversize.txt" "${padding}")
git("${repo}" add planted/oversize.txt)
check("${repo}" 1 "oversized tracked file")
git("${repo}" rm -q -f -- planted/oversize.txt)

# A run below the repository root still checks the whole tree: the oversized
# file at the root is caught from a subdirectory (the listing is top-anchored).
file(MAKE_DIRECTORY "${repo}/sub")
file(WRITE "${repo}/sub/keep.txt" "keep\n")
git("${repo}" add sub/keep.txt)
file(WRITE "${repo}/root-oversize.txt" "${padding}")
git("${repo}" add root-oversize.txt)
check("${repo}/sub" 1 "oversized tracked file")
git("${repo}" rm -q -f -- root-oversize.txt)
git("${repo}" rm -q -f -- sub/keep.txt)

# The size check reads the staged blob, not the worktree copy: a staged
# oversized blob is caught even when the worktree copy is truncated to empty.
file(MAKE_DIRECTORY "${repo}/planted")
file(WRITE "${repo}/planted/evil.bin" "${padding}")
git("${repo}" add planted/evil.bin)
file(WRITE "${repo}/planted/evil.bin" "")
check("${repo}" 1 "oversized tracked file")
git("${repo}" rm -q -f -- planted/evil.bin)

# The binary check also reads the staged blob: a staged NUL blob is caught even
# when the worktree copy is plain text.
file(MAKE_DIRECTORY "${repo}/planted")
file(COPY "${JW_SOURCE_DIR}/tests/data/m68000-movem.bin" DESTINATION "${repo}/planted")
git("${repo}" add planted/m68000-movem.bin)
file(WRITE "${repo}/planted/m68000-movem.bin" "now text\n")
check("${repo}" 1 "unlisted binary file")
git("${repo}" rm -q -f -- planted/m68000-movem.bin)

# An allowlist entry is matched as one whole line. A second path that begins
# with a listed entry and continues after a newline must not borrow its permit
# by splitting into several match candidates; the listed path itself still passes.
string(ASCII 10 nl)
file(COPY "${JW_SOURCE_DIR}/tests/data/m68000-movem.bin" DESTINATION "${repo}/planted")
file(RENAME "${repo}/planted/m68000-movem.bin" "${repo}/tests/data/m68000-movem.bin${nl}zzz")
git("${repo}" add "tests/data/m68000-movem.bin${nl}zzz")
check("${repo}" 1 "unlisted binary file")
git("${repo}" rm -q -f -- "tests/data/m68000-movem.bin${nl}zzz")

# The allowlist permits known binaries by path but never exempts the size limit:
# an oversized file at an allowlisted path is still refused.
file(WRITE "${repo}/tests/data/m68000-movem.bin" "${padding}")
git("${repo}" add tests/data/m68000-movem.bin)
check("${repo}" 1 "oversized tracked file")
file(COPY "${JW_SOURCE_DIR}/tests/data/m68000-movem.bin" DESTINATION "${repo}/tests/data")
git("${repo}" add tests/data/m68000-movem.bin)
check("${repo}" 0 "^$")

# A path staged as a symlink is refused from the index mode even when the
# worktree copy is a regular file, so the worktree check alone cannot mask it.
file(MAKE_DIRECTORY "${repo}/planted")
file(CREATE_LINK "missing-target" "${repo}/planted/link" SYMBOLIC)
git("${repo}" add planted/link)
file(REMOVE "${repo}/planted/link")
file(WRITE "${repo}/planted/link" "regular\n")
check("${repo}" 1 "non-regular tracked path")
git("${repo}" rm -q -f -- planted/link)

# A blob the tool cannot read must fail closed, not pass silently: stage a file,
# delete its loose object, and require the named refusal.
file(MAKE_DIRECTORY "${repo}/planted")
file(WRITE "${repo}/planted/unreadable.txt" "unreadable\n")
git("${repo}" add planted/unreadable.txt)
execute_process(COMMAND "${JW_GIT}" -C "${repo}" ls-files -s -- planted/unreadable.txt
  OUTPUT_VARIABLE entry OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE result TIMEOUT 10)
if(NOT result STREQUAL "0")
  message(FATAL_ERROR "public tree: cannot resolve planted blob entry")
endif()
string(REGEX REPLACE "^[^ ]+ ([0-9a-f]+) .*$" "\\1" blob "${entry}")
string(SUBSTRING "${blob}" 0 2 blob_dir)
string(SUBSTRING "${blob}" 2 -1 blob_rest)
file(REMOVE "${repo}/.git/objects/${blob_dir}/${blob_rest}")
check("${repo}" 1 "cannot read the index blob")
git("${repo}" rm -q -f -- planted/unreadable.txt)

# A tracked file deleted from the worktree but not staged is reported as absent.
file(MAKE_DIRECTORY "${repo}/planted")
file(WRITE "${repo}/planted/gone.txt" "gone\n")
git("${repo}" add planted/gone.txt)
file(REMOVE "${repo}/planted/gone.txt")
check("${repo}" 1 "absent from the worktree")
git("${repo}" rm -q --cached -- planted/gone.txt)

# A non-ASCII tracked name is read raw (NUL-delimited), not C-quoted and
# misreported as absent from the worktree.
file(WRITE "${repo}/café.txt" "utf8\n")
git("${repo}" add "café.txt")
check("${repo}" 0 "^$")
git("${repo}" rm -q -f -- "café.txt")

# An empty index fails closed instead of passing vacuously.
file(MAKE_DIRECTORY "${JW_TEST_DIR}/empty")
git("${JW_TEST_DIR}/empty" init -q)
check("${JW_TEST_DIR}/empty" 1 "cannot be vacuous")

# Every allowlist entry must be tracked in the source tree, or it is a dead permit.
file(READ "${JW_SOURCE_DIR}/tools/public-tree-allowlist.txt" allowlist_text)
string(REPLACE "\n" ";" allowlist_entries "${allowlist_text}")
list(REMOVE_ITEM allowlist_entries "")
list(LENGTH allowlist_entries allowlist_count)
if(NOT allowlist_count EQUAL 9)
  message(FATAL_ERROR "public tree: allowlist has ${allowlist_count} entries, expected 9")
endif()
foreach(entry IN LISTS allowlist_entries)
  execute_process(COMMAND "${JW_GIT}" -C "${JW_SOURCE_DIR}" ls-files --error-unmatch -- "${entry}"
    RESULT_VARIABLE result OUTPUT_QUIET ERROR_QUIET TIMEOUT 10)
  if(NOT result STREQUAL "0")
    message(FATAL_ERROR "public tree: allowlist entry is not tracked: ${entry}")
  endif()
endforeach()

# Home paths are assembled here so this file does not hold one.
set(root "/")
set(users "Users")
foreach(path "${root}${users}/someone" "${root}home/someone" "C:\\${users}\\someone")
  file(WRITE "${repo}/notes" "see ${path}\n")
  git("${repo}" add notes)
  check("${repo}" 1 "absolute home path")
endforeach()
