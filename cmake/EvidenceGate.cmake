cmake_minimum_required(VERSION 3.20)
# File-level evidence gate: doc-number, corpus-digest and evidence-row parity.
#   JW_ROOT      repository root (required)
#   JW_DOC_ROOT  root holding the files to check (default JW_ROOT)
#   JW_MODE      check runs the checks on JW_DOC_ROOT only; the default is check
# Every failure reports a JW_EVIDENCE_GATE: marker on stderr.
#
# The figure source is the committed jw:cpu-summary block in docs/supported.md,
# never a hard-coded measured constant, so a later phase can regenerate the
# block and this gate stays green. The built jw_cpu_support_set test remains the
# authority that the block equals the measurement; this gate is a change
# detector over the documents, corpus bytes and evidence rows.
if(NOT DEFINED JW_ROOT OR "${JW_ROOT}" STREQUAL "")
  message(FATAL_ERROR "JW_EVIDENCE_GATE: JW_ROOT is required")
endif()
if(NOT DEFINED JW_DOC_ROOT OR "${JW_DOC_ROOT}" STREQUAL "")
  set(JW_DOC_ROOT "${JW_ROOT}")
endif()
if(NOT DEFINED JW_MODE OR "${JW_MODE}" STREQUAL "")
  set(JW_MODE "check")
endif()

# Read a regular, in-bounds file under root with CRLF normalized to LF. A path
# that is missing, a directory, a symlink, or larger than 1 MiB is refused, and
# the resolved path must stay under the check root (T-49-01).
function(read_file root relative out)
  set(path "${root}/${relative}")
  if(NOT EXISTS "${path}")
    message(FATAL_ERROR "JW_EVIDENCE_GATE: ${relative} is missing under ${root}")
  endif()
  if(IS_DIRECTORY "${path}")
    message(FATAL_ERROR "JW_EVIDENCE_GATE: ${relative} is a directory, not a file")
  endif()
  if(IS_SYMLINK "${path}")
    message(FATAL_ERROR "JW_EVIDENCE_GATE: ${relative} is a symlink")
  endif()
  file(SIZE "${path}" size)
  if(size LESS 1 OR size GREATER 1048576)
    message(FATAL_ERROR "JW_EVIDENCE_GATE: ${relative} is outside the 1..1048576 byte bound")
  endif()
  file(REAL_PATH "${path}" resolved)
  file(REAL_PATH "${root}" resolved_root)
  string(REGEX REPLACE "/+$" "" resolved_root "${resolved_root}")
  string(FIND "${resolved}" "${resolved_root}/" inside)
  if(NOT inside EQUAL 0)
    message(FATAL_ERROR "JW_EVIDENCE_GATE: ${relative} resolves outside the check root")
  endif()
  file(READ "${path}" text)
  string(REPLACE "\r\n" "\n" text "${text}")
  set(${out} "${text}" PARENT_SCOPE)
endfunction()

# The text between two marker comments, without the newline after the opener and
# the newline before the closer. Copied from tests/TestCpuSupportSet.cmake.
function(block_of text name where out)
  set(opener "<!-- jw:${name}:begin -->\n")
  set(closer "<!-- jw:${name}:end -->")
  string(FIND "${text}" "${opener}" begin)
  string(FIND "${text}" "${closer}" end)
  if(begin EQUAL -1 OR end EQUAL -1 OR end LESS begin)
    message(FATAL_ERROR "JW_EVIDENCE_GATE: ${where} has no jw:${name} block")
  endif()
  string(LENGTH "${opener}" opener_length)
  math(EXPR start "${begin} + ${opener_length}")
  math(EXPR length "${end} - ${start}")
  if(length LESS 1)
    message(FATAL_ERROR "JW_EVIDENCE_GATE: ${where} has an empty jw:${name} block")
  endif()
  string(SUBSTRING "${text}" ${start} ${length} block)
  set(${out} "${block}" PARENT_SCOPE)
endfunction()

# Parse every figure the checks need out of the committed jw:cpu-summary block.
# The figures are set in the caller's scope as comma-stripped integers. A missing
# or non-numeric figure fails with the marker instead of passing vacuously.
function(parse_summary block)
  string(REGEX MATCH "accepts ([0-9,]+) of the ([0-9,]+) opcode words on profiles 2 and 3" match "${block}")
  if("${match}" STREQUAL "")
    message(FATAL_ERROR "JW_EVIDENCE_GATE: the jw:cpu-summary block has no profiles 2 and 3 accepted figure")
  endif()
  set(profiles23_accepted "${CMAKE_MATCH_1}")
  set(profiles23_total "${CMAKE_MATCH_2}")

  string(REGEX MATCH ", ([0-9,]+) on profile 1 and ([0-9,]+) on profile 4" match "${block}")
  if("${match}" STREQUAL "")
    message(FATAL_ERROR "JW_EVIDENCE_GATE: the jw:cpu-summary block has no profile 1 and profile 4 figures")
  endif()
  set(profile1 "${CMAKE_MATCH_1}")
  set(profile4 "${CMAKE_MATCH_2}")

  string(REGEX MATCH "which is ([0-9,]+) more than profiles 2 and 3" match "${block}")
  if("${match}" STREQUAL "")
    message(FATAL_ERROR "JW_EVIDENCE_GATE: the jw:cpu-summary block has no added figure")
  endif()
  set(added "${CMAKE_MATCH_1}")

  string(REGEX MATCH "covered by ([0-9,]+) form rows of .tests/cpu_exceptions.h. besides ([0-9,]+) rows for the exception classes" match "${block}")
  if("${match}" STREQUAL "")
    message(FATAL_ERROR "JW_EVIDENCE_GATE: the jw:cpu-summary block has no profile 4 row figures")
  endif()
  set(profile4_added_rows "${CMAKE_MATCH_1}")
  set(profile4_class_rows "${CMAKE_MATCH_2}")

  string(REGEX MATCH "covered by ([0-9,]+) form rows: ([0-9,]+) pairs of .tests/cpu_pairs.h. and ([0-9,]+) further rows, of which ([0-9,]+) carry a pinned corpus case and ([0-9,]+) a hand-derived vector" match "${block}")
  if("${match}" STREQUAL "")
    message(FATAL_ERROR "JW_EVIDENCE_GATE: the jw:cpu-summary block has no total row figures")
  endif()
  set(total_rows "${CMAKE_MATCH_1}")
  set(pairs "${CMAKE_MATCH_2}")
  set(further_rows "${CMAKE_MATCH_3}")
  set(corpus_flags "${CMAKE_MATCH_4}")
  set(vector_flags "${CMAKE_MATCH_5}")

  foreach(entry
      "FIG_PROFILES23_ACCEPTED|${profiles23_accepted}"
      "FIG_PROFILES23_TOTAL|${profiles23_total}"
      "FIG_PROFILE1|${profile1}"
      "FIG_PROFILE4|${profile4}"
      "FIG_ADDED|${added}"
      "FIG_P4_ADDED_ROWS|${profile4_added_rows}"
      "FIG_P4_CLASS_ROWS|${profile4_class_rows}"
      "FIG_TOTAL_ROWS|${total_rows}"
      "FIG_PAIRS|${pairs}"
      "FIG_FURTHER_ROWS|${further_rows}"
      "FIG_CORPUS_FLAGS|${corpus_flags}"
      "FIG_VECTOR_FLAGS|${vector_flags}")
    string(REPLACE "|" ";" parts "${entry}")
    list(GET parts 0 name)
    list(GET parts 1 value)
    string(REPLACE "," "" value "${value}")
    if(NOT "${value}" MATCHES "^[0-9]+$")
      message(FATAL_ERROR "JW_EVIDENCE_GATE: the jw:cpu-summary block has a non-numeric ${name}")
    endif()
    set(${name} "${value}" PARENT_SCOPE)
  endforeach()
endfunction()

# Append a failure naming the document and offending number when a scanned
# figure is not one of the accepted figures (or the 65,536-word total).
function(gate_figure value document label)
  string(REPLACE "," "" number "${value}")
  set(allowed ${FIG_PROFILES23_ACCEPTED} ${FIG_PROFILES23_TOTAL} ${FIG_PROFILE1}
      ${FIG_PROFILE4} ${FIG_ADDED} 65536)
  set(ok FALSE)
  foreach(figure IN LISTS allowed)
    if("${number}" STREQUAL "${figure}")
      set(ok TRUE)
    endif()
  endforeach()
  if(NOT ok)
    list(APPEND failures "${document}: ${value} (${label})")
    set(failures "${failures}" PARENT_SCOPE)
  endif()
endfunction()

# Append a failure when an exact-sentence capture is not the parsed figure.
function(expect_figure actual expected document label)
  string(REPLACE "," "" number "${actual}")
  if(NOT "${number}" STREQUAL "${expected}")
    list(APPEND failures "${document}: ${actual} (${label})")
    set(failures "${failures}" PARENT_SCOPE)
  endif()
endfunction()

# Gate only accepted-word figures: every scan pattern carries accepted-word
# context, so incidental figures (the video bitmap line among them) are never
# captured. All four CPU documents are scanned before a single failure, and the
# marker names every failing document and its offending number.
function(check_doc_numbers root)
  set(failures "")
  set(documents README.md docs/supported.md docs/native-contract.md docs/development-guest.md)
  foreach(document IN LISTS documents)
    read_file("${root}" "${document}" text)

    string(REGEX MATCHALL "accepts ([0-9,]+) of the ([0-9,]+) opcode words" phrases "${text}")
    foreach(phrase IN LISTS phrases)
      string(REGEX MATCH "accepts ([0-9,]+) of the ([0-9,]+) opcode words" whole "${phrase}")
      gate_figure("${CMAKE_MATCH_1}" "${document}" "accepted")
      gate_figure("${CMAKE_MATCH_2}" "${document}" "total")
    endforeach()

    string(REGEX MATCHALL ", ([0-9,]+) on profile 1 and ([0-9,]+) on profile 4" phrases "${text}")
    foreach(phrase IN LISTS phrases)
      string(REGEX MATCH ", ([0-9,]+) on profile 1 and ([0-9,]+) on profile 4" whole "${phrase}")
      gate_figure("${CMAKE_MATCH_1}" "${document}" "profile 1")
      gate_figure("${CMAKE_MATCH_2}" "${document}" "profile 4")
    endforeach()

    string(REGEX MATCHALL "which is ([0-9,]+) more than profiles 2 and 3" phrases "${text}")
    foreach(phrase IN LISTS phrases)
      string(REGEX MATCH "which is ([0-9,]+) more than profiles 2 and 3" whole "${phrase}")
      gate_figure("${CMAKE_MATCH_1}" "${document}" "added")
    endforeach()

    string(REGEX MATCHALL ", ([0-9,]+) more than profiles 2 and" phrases "${text}")
    foreach(phrase IN LISTS phrases)
      string(REGEX MATCH ", ([0-9,]+) more than profiles 2 and" whole "${phrase}")
      gate_figure("${CMAKE_MATCH_1}" "${document}" "added")
    endforeach()
  endforeach()

  # Bind the exact sentences so a swapped, lost or stale figure is collected with
  # its document name rather than silently matching a different number.
  read_file("${root}" docs/supported.md page)
  string(REGEX MATCH "accepts ([0-9,]+) of the ([0-9,]+) opcode words on profiles 2 and 3 [(][0-9,]+ legal and [0-9]+ privileged[)], ([0-9,]+) on profile 1 and ([0-9,]+) on profile 4 [(][0-9,]+ legal and [0-9]+ privileged[)], which is ([0-9,]+) more than profiles 2 and 3" sentence "${page}")
  if("${sentence}" STREQUAL "")
    list(APPEND failures "docs/supported.md: the accepted-word sentence is missing or malformed")
  else()
    set(shown_profiles23_accepted "${CMAKE_MATCH_1}")
    set(shown_profiles23_total "${CMAKE_MATCH_2}")
    set(shown_profile1 "${CMAKE_MATCH_3}")
    set(shown_profile4 "${CMAKE_MATCH_4}")
    set(shown_added "${CMAKE_MATCH_5}")
    expect_figure("${shown_profiles23_accepted}" "${FIG_PROFILES23_ACCEPTED}" "docs/supported.md" "profiles 2 and 3 accepted")
    expect_figure("${shown_profiles23_total}" "${FIG_PROFILES23_TOTAL}" "docs/supported.md" "total")
    expect_figure("${shown_profile1}" "${FIG_PROFILE1}" "docs/supported.md" "profile 1")
    expect_figure("${shown_profile4}" "${FIG_PROFILE4}" "docs/supported.md" "profile 4")
    expect_figure("${shown_added}" "${FIG_ADDED}" "docs/supported.md" "added")
  endif()

  read_file("${root}" docs/native-contract.md contract)
  string(REGEX MATCH "Profile 4 accepts ([0-9,]+) of the ([0-9,]+) opcode words, ([0-9,]+) more than profiles 2 and" sentence "${contract}")
  if("${sentence}" STREQUAL "")
    list(APPEND failures "docs/native-contract.md: the profile 4 accepted-word sentence is missing or malformed")
  else()
    set(shown_profile4 "${CMAKE_MATCH_1}")
    set(shown_added "${CMAKE_MATCH_3}")
    expect_figure("${shown_profile4}" "${FIG_PROFILE4}" "docs/native-contract.md" "profile 4 accepted")
    expect_figure("${shown_added}" "${FIG_ADDED}" "docs/native-contract.md" "added")
  endif()

  if(NOT "${failures}" STREQUAL "")
    string(REPLACE ";" ", " joined "${failures}")
    message(FATAL_ERROR "JW_EVIDENCE_GATE: accepted-word figures disagree with the jw:cpu-summary block: ${joined}")
  endif()
endfunction()

# Every committed corpus slice matches the copied native contract exactly: the
# contract's slice table and tests/data must hold the same file names, in the
# same number, with each file's SHA-256 equal to its recorded row. A deleted
# slice, a swapped digest or an unrecorded file fails. The slices are read from
# the check root, not the source tree, so a mutation control can change a copied
# byte.
function(check_corpus_digests root)
  read_file("${root}" docs/native-contract.md contract)
  # The known slice set is the corpus contract, not whatever the glob happens to
  # return: deleting a slice and its table row must not shrink the check.
  set(known_slices
      m68000-slice.bin
      m68000-breadth-1.bin
      m68000-breadth-2.bin
      m68000-breadth-3.bin
      m68000-breadth-4.bin
      m68000-breadth-5.bin
      m68000-exceptions-1.bin
      m68000-movem.bin
      m68000-arith-ea.bin)
  list(LENGTH known_slices known_count)
  # The slice table row is "| `name` | bytes | `sha256` | ...". CMake's regex
  # engine has no {64} quantifier, so capture the hex and check its length.
  string(REGEX MATCHALL "\\| `([^`]+)` \\| [0-9,]+ \\| `([0-9a-f]+)` \\|" rows "${contract}")
  set(recorded_names "")
  set(recorded_digests "")
  foreach(row IN LISTS rows)
    string(REGEX MATCH "\\| `([^`]+)` \\| [0-9,]+ \\| `([0-9a-f]+)` \\|" whole "${row}")
    set(name "${CMAKE_MATCH_1}")
    set(digest "${CMAKE_MATCH_2}")
    string(LENGTH "${digest}" digest_length)
    if(NOT digest_length EQUAL 64)
      message(FATAL_ERROR "JW_EVIDENCE_GATE: docs/native-contract.md has a malformed SHA-256 for ${name}")
    endif()
    list(APPEND recorded_names "${name}")
    list(APPEND recorded_digests "${digest}")
  endforeach()
  list(LENGTH recorded_names recorded_count)
  if(NOT recorded_count EQUAL known_count)
    message(FATAL_ERROR "JW_EVIDENCE_GATE: docs/native-contract.md records ${recorded_count} corpus slices, expected ${known_count}")
  endif()
  foreach(name IN LISTS known_slices)
    list(FIND recorded_names "${name}" index)
    if(index EQUAL -1)
      message(FATAL_ERROR "JW_EVIDENCE_GATE: docs/native-contract.md does not record the corpus slice tests/data/${name}")
    endif()
  endforeach()
  file(GLOB slices "${root}/tests/data/*")
  list(LENGTH slices count)
  if(count LESS 1)
    message(FATAL_ERROR "JW_EVIDENCE_GATE: tests/data holds no corpus slice under ${root}")
  endif()
  if(NOT count EQUAL known_count)
    message(FATAL_ERROR "JW_EVIDENCE_GATE: tests/data holds ${count} corpus slices, expected ${known_count}")
  endif()
  foreach(slice IN LISTS slices)
    if(IS_DIRECTORY "${slice}")
      message(FATAL_ERROR "JW_EVIDENCE_GATE: a corpus entry is a directory: ${slice}")
    endif()
    file(SIZE "${slice}" size)
    if(size LESS 1 OR size GREATER 1048576)
      message(FATAL_ERROR "JW_EVIDENCE_GATE: a corpus slice is outside the 1..1048576 byte bound: ${slice}")
    endif()
    get_filename_component(name "${slice}" NAME)
    list(FIND known_slices "${name}" known_index)
    if(known_index EQUAL -1)
      message(FATAL_ERROR "JW_EVIDENCE_GATE: tests/data/${name} is not a known corpus slice")
    endif()
    file(SHA256 "${slice}" digest)
    list(FIND recorded_names "${name}" index)
    if(index EQUAL -1)
      message(FATAL_ERROR "JW_EVIDENCE_GATE: docs/native-contract.md does not record the corpus slice tests/data/${name}")
    endif()
    list(GET recorded_digests ${index} recorded)
    if(NOT digest STREQUAL recorded)
      message(FATAL_ERROR "JW_EVIDENCE_GATE: docs/native-contract.md records SHA-256 ${recorded} for tests/data/${name}, but the file is ${digest}")
    endif()
  endforeach()
endfunction()

# The row body of one evidence array: from its declaration to the next "\n};".
function(array_body text declaration out)
  string(FIND "${text}" "${declaration}" start)
  if(start EQUAL -1)
    message(FATAL_ERROR "JW_EVIDENCE_GATE: row array '${declaration}' is missing")
  endif()
  string(SUBSTRING "${text}" ${start} -1 rest)
  string(FIND "${rest}" "\n};" end)
  if(end EQUAL -1)
    message(FATAL_ERROR "JW_EVIDENCE_GATE: row array '${declaration}' has no terminator")
  endif()
  string(SUBSTRING "${rest}" 0 ${end} body)
  set(${out} "${body}" PARENT_SCOPE)
endfunction()

# One row per line: count the "    {" lines inside an array body. This is a
# proxy for the row count; the built sweep remains the authority for row
# matching. The convention keeps one row on one line. When skip_pending is true
# a FORM_PENDING row is not counted, matching the emitter, which drops such rows
# before it builds its evidence set and figures.
function(array_rows text declaration skip_pending out)
  array_body("${text}" "${declaration}" body)
  string(REPLACE "\n" ";" lines "${body}")
  set(count 0)
  foreach(line IN LISTS lines)
    if(skip_pending AND "${line}" MATCHES "FORM_PENDING")
      continue()
    endif()
    if("${line}" MATCHES "^    [{]")
      math(EXPR count "${count} + 1")
    endif()
  endforeach()
  set(${out} "${count}" PARENT_SCOPE)
endfunction()

# Count a flag token inside an array body, skipping FORM_PENDING rows when
# skip_pending is true for the same reason as array_rows.
function(array_flags text declaration token skip_pending out)
  array_body("${text}" "${declaration}" body)
  string(REPLACE "\n" ";" lines "${body}")
  set(count 0)
  foreach(line IN LISTS lines)
    if(skip_pending AND "${line}" MATCHES "FORM_PENDING")
      continue()
    endif()
    string(REGEX MATCHALL "${token}" hits "${line}")
    list(LENGTH hits n)
    math(EXPR count "${count} + ${n}")
  endforeach()
  set(${out} "${count}" PARENT_SCOPE)
endfunction()

function(check_row_count name actual expected)
  if(NOT "${actual}" STREQUAL "${expected}")
    list(APPEND failures "row parity: ${name} has ${actual} rows, expected ${expected}")
    set(failures "${failures}" PARENT_SCOPE)
  endif()
endfunction()

function(check_flag_count name actual expected)
  if(NOT "${actual}" STREQUAL "${expected}")
    list(APPEND failures "row parity: ${name} has ${actual} flags, expected ${expected}")
    set(failures "${failures}" PARENT_SCOPE)
  endif()
endfunction()

# Evidence-row counts match the parsed block figures: the pairs array, the three
# breadth arrays (whose FORM_PENDING rows the emitter drops), the profile-4 row
# arrays and the corpus/vector flags in the breadth arrays. The parsed total must
# also equal pairs plus further rows.
function(check_row_parity root)
  set(failures "")
  read_file("${root}" tests/cpu_pairs.h pairs_text)
  read_file("${root}" tests/cpu_breadth.h breadth_text)
  read_file("${root}" tests/cpu_exceptions.h exceptions_text)

  array_rows("${pairs_text}" "static const pair pairs[] = {" FALSE pairs)
  array_rows("${breadth_text}" "static const breadth_form breadth_forms[] = {" TRUE breadth_forms)
  array_rows("${breadth_text}" "static const breadth_form baseline_extras[] = {" TRUE baseline_extras)
  array_rows("${breadth_text}" "static const breadth_form legacy_forms[] = {" TRUE legacy_forms)
  array_rows("${exceptions_text}" "static const breadth_form p4_added_rows[] = {" FALSE p4_added_rows)
  array_rows("${exceptions_text}" "static const breadth_form p4_class_rows[] = {" FALSE p4_class_rows)
  math(EXPR further "${breadth_forms} + ${baseline_extras} + ${legacy_forms}")
  math(EXPR total "${pairs} + ${further}")

  array_flags("${breadth_text}" "static const breadth_form breadth_forms[] = {" FORM_CORPUS TRUE corpus_breadth)
  array_flags("${breadth_text}" "static const breadth_form baseline_extras[] = {" FORM_CORPUS TRUE corpus_baseline)
  array_flags("${breadth_text}" "static const breadth_form legacy_forms[] = {" FORM_CORPUS TRUE corpus_legacy)
  math(EXPR corpus "${corpus_breadth} + ${corpus_baseline} + ${corpus_legacy}")
  array_flags("${breadth_text}" "static const breadth_form breadth_forms[] = {" FORM_VECTOR TRUE vector_breadth)
  array_flags("${breadth_text}" "static const breadth_form baseline_extras[] = {" FORM_VECTOR TRUE vector_baseline)
  array_flags("${breadth_text}" "static const breadth_form legacy_forms[] = {" FORM_VECTOR TRUE vector_legacy)
  math(EXPR vector "${vector_breadth} + ${vector_baseline} + ${vector_legacy}")

  check_row_count("pairs" "${pairs}" "${FIG_PAIRS}")
  check_row_count("further rows" "${further}" "${FIG_FURTHER_ROWS}")
  check_row_count("total rows" "${total}" "${FIG_TOTAL_ROWS}")
  check_row_count("profile 4 added rows" "${p4_added_rows}" "${FIG_P4_ADDED_ROWS}")
  check_row_count("profile 4 class rows" "${p4_class_rows}" "${FIG_P4_CLASS_ROWS}")
  check_flag_count("corpus" "${corpus}" "${FIG_CORPUS_FLAGS}")
  check_flag_count("vector" "${vector}" "${FIG_VECTOR_FLAGS}")

  if(NOT "${failures}" STREQUAL "")
    string(REPLACE ";" ", " joined "${failures}")
    message(FATAL_ERROR "JW_EVIDENCE_GATE: ${joined}")
  endif()
endfunction()

# The canonical run-metric terms are defined once in
# docs/reproducible-evidence.md#measured-replay-progress, and docs/supported.md
# uses both terms and keeps the pointer to that section. A missing canonical
# phrase or public term fails naming the document and term, so the public and
# private records cannot drift while a later phase advances the figures.
function(check_metric_terms root)
  set(failures "")
  read_file("${root}" docs/reproducible-evidence.md evidence)
  set(definitions
      "\"Last completed run\" is the highest run index the replay finished."
      "\"Last changed run\" is the run whose state changed before the stop, entered but not completed.")
  foreach(definition IN LISTS definitions)
    string(FIND "${evidence}" "${definition}" at)
    if(at EQUAL -1)
      list(APPEND failures "docs/reproducible-evidence.md: ${definition}")
    endif()
  endforeach()

  read_file("${root}" docs/supported.md page)
  set(terms
      "last completed run"
      "last changed run"
      "reproducible-evidence.md#measured-replay-progress")
  foreach(term IN LISTS terms)
    string(FIND "${page}" "${term}" at)
    if(at EQUAL -1)
      list(APPEND failures "docs/supported.md: ${term}")
    endif()
  endforeach()

  # The public progress prose compares like units: a guest-field marker is never
  # compared to a bare run index such as "beyond the last completed run (222)".
  # This is a change detector over the wording, independent of the figures.
  string(REGEX MATCHALL "beyond the last completed run [(][0-9]+[)]" unlike_evidence "${evidence}")
  if(NOT "${unlike_evidence}" STREQUAL "")
    list(APPEND failures "docs/reproducible-evidence.md: a guest-field marker is compared to a bare run index")
  endif()
  string(REGEX MATCHALL "beyond the last completed run [(][0-9]+[)]" unlike_page "${page}")
  if(NOT "${unlike_page}" STREQUAL "")
    list(APPEND failures "docs/supported.md: a guest-field marker is compared to a bare run index")
  endif()

  if(NOT "${failures}" STREQUAL "")
    string(REPLACE ";" ", " joined "${failures}")
    message(FATAL_ERROR "JW_EVIDENCE_GATE: the run metric terms are missing or inconsistent: ${joined}")
  endif()
endfunction()

function(run_checks root)
  read_file("${root}" docs/supported.md page)
  block_of("${page}" cpu-summary docs/supported.md block)
  parse_summary("${block}")
  check_doc_numbers("${root}")
  check_corpus_digests("${root}")
  check_row_parity("${root}")
  check_metric_terms("${root}")
endfunction()

if(JW_MODE STREQUAL "check")
  run_checks("${JW_DOC_ROOT}")
  return()
endif()
run_checks("${JW_DOC_ROOT}")
