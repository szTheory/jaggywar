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

# GET a projection field, recording "progress_projection <field>" when the read
# fails so a malformed or missing field never passes vacuously. The remaining
# arguments are the JSON path.
function(progress_projection_get out json reason)
  string(JSON value ERROR_VARIABLE error GET "${json}" ${ARGN})
  if(error)
    list(APPEND failures "docs/progress-projection.json: progress_projection ${reason}")
    set(failures "${failures}" PARENT_SCOPE)
    set(${out} "" PARENT_SCOPE)
    return()
  endif()
  set(${out} "${value}" PARENT_SCOPE)
endfunction()

# TYPE a projection node, recording the same named failure when it is absent.
function(progress_projection_type out json reason)
  string(JSON type ERROR_VARIABLE error TYPE "${json}" ${ARGN})
  if(error)
    list(APPEND failures "docs/progress-projection.json: progress_projection ${reason}")
    set(failures "${failures}" PARENT_SCOPE)
    set(${out} "" PARENT_SCOPE)
    return()
  endif()
  set(${out} "${type}" PARENT_SCOPE)
endfunction()

# Compare one integer capture in a flattened document to a projection value.
# Every occurrence is checked, so a second stale figure appended to the same
# document cannot pass on the strength of the first one.
function(progress_expect_figure flat document pattern label expected)
  string(REGEX MATCHALL "${pattern}" wholes "${flat}")
  if("${wholes}" STREQUAL "")
    list(APPEND failures "${document}: progress_figure ${label} (missing)")
    set(failures "${failures}" PARENT_SCOPE)
    return()
  endif()
  foreach(whole IN LISTS wholes)
    string(REGEX MATCH "${pattern}" _ "${whole}")
    string(REPLACE "," "" shown "${CMAKE_MATCH_1}")
    if(NOT "${shown}" STREQUAL "${expected}")
      list(APPEND failures "${document}: progress_figure ${label}")
      set(failures "${failures}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
endfunction()

# Compare a rendered two-decimal ratio to the measured fields/runs ratio, using
# the same integer-hundredths arithmetic as tests/TestRunFieldUnit.cmake.
function(progress_expect_ratio flat document pattern label fields_measured runs_measured)
  if(NOT "${fields_measured}" MATCHES "^[0-9]+$" OR
     NOT "${runs_measured}" MATCHES "^[0-9]+$" OR
     "${runs_measured}" EQUAL 0)
    list(APPEND failures "${document}: progress_figure ${label} (measurement)")
    set(failures "${failures}" PARENT_SCOPE)
    return()
  endif()
  string(REGEX MATCHALL "${pattern}" wholes "${flat}")
  if("${wholes}" STREQUAL "")
    list(APPEND failures "${document}: progress_figure ${label} (missing)")
    set(failures "${failures}" PARENT_SCOPE)
    return()
  endif()
  foreach(whole IN LISTS wholes)
    string(REGEX MATCH "${pattern}" _ "${whole}")
    set(shown_ratio "${CMAKE_MATCH_1}")
    string(REGEX MATCH "^([0-9]+)[.]([0-9][0-9])$" parts "${shown_ratio}")
    if("${parts}" STREQUAL "")
      list(APPEND failures "${document}: progress_figure ${label}")
      set(failures "${failures}" PARENT_SCOPE)
      return()
    endif()
    set(ratio_whole "${CMAKE_MATCH_1}")
    set(ratio_frac "${CMAKE_MATCH_2}0")
    string(SUBSTRING "${ratio_frac}" 0 3 ratio_milli)
    math(EXPR shown_hundredths "(${ratio_whole} * 1000 + ${ratio_milli} + 5) / 10")
    math(EXPR expected_hundredths
      "(${fields_measured} * 100 + ${runs_measured} / 2) / ${runs_measured}")
    if(NOT shown_hundredths EQUAL expected_hundredths)
      list(APPEND failures "${document}: progress_figure ${label}")
      set(failures "${failures}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
endfunction()

# Require a language phrase in a flattened document.
function(progress_expect_phrase flat document phrase)
  string(FIND "${flat}" "${phrase}" at)
  if(at EQUAL -1)
    list(APPEND failures "${document}: progress_language ${phrase}")
    set(failures "${failures}" PARENT_SCOPE)
  endif()
endfunction()

# Compare every integer capture of a continuation phrase in a flattened document
# to the projection's budget values. Every occurrence is checked, so a second
# stale phrase cannot pass on the strength of the first one. A missing phrase and
# a wrong capture both fail with the same named continuation_<label> reason.
function(continuation_expect_captures flat document pattern reason)
  set(expected ${ARGN})
  string(REGEX MATCHALL "${pattern}" wholes "${flat}")
  if("${wholes}" STREQUAL "")
    list(APPEND failures "${document}: ${reason} (missing)")
    set(failures "${failures}" PARENT_SCOPE)
    return()
  endif()
  foreach(whole IN LISTS wholes)
    string(REGEX MATCH "${pattern}" _ "${whole}")
    set(index 1)
    foreach(want IN LISTS expected)
      set(match_name "CMAKE_MATCH_${index}")
      if(NOT "${${match_name}}" STREQUAL "${want}")
        list(APPEND failures "${document}: ${reason}")
        set(failures "${failures}" PARENT_SCOPE)
        return()
      endif()
      math(EXPR index "${index} + 1")
    endforeach()
  endforeach()
endfunction()

# The public measured-progress prose is checked against the tracked projection,
# never the private end record. The marked jw:measured-progress block is the
# canonical record: its normalized SHA-256 is compared to the frozen
# prior_public_section_digest, and the accepted-word figures, the measured-progress
# figures and the continuation budget/decode figures are compared to projection
# fields in the block and in docs/supported.md's ## Measured progress section.
# The projection identity fields are checked by check_projection_identity and the
# continuation figures by check_continuation_figures; the built jw_cpu_support_set
# test remains the authority for the accepted set. Expected values come from the
# projection, never a literal.
function(check_progress_projection root)
  set(failures "")
  read_file("${root}" docs/progress-projection.json json)

  progress_projection_get(schema "${json}" schema schema)
  if(NOT "${schema}" STREQUAL "1")
    list(APPEND failures "docs/progress-projection.json: progress_projection schema")
  endif()

  progress_projection_get(expected_digest "${json}" prior_public_section_digest
    prior_public_section_digest)
  string(LENGTH "${expected_digest}" digest_length)
  string(REGEX MATCH "^[0-9a-f]+$" digest_hex "${expected_digest}")
  if(NOT digest_length EQUAL 64 OR NOT "${digest_hex}" STREQUAL "${expected_digest}")
    list(APPEND failures "docs/progress-projection.json: progress_projection prior_public_section_digest")
  endif()

  progress_projection_get(public_source "${json}" prior_public_section_source
    prior_public_section_source)
  string(FIND "${public_source}" "reproducible-evidence.md#measured-replay-progress" source_at)
  if("${public_source}" STREQUAL "" OR source_at EQUAL -1)
    list(APPEND failures "docs/progress-projection.json: progress_projection prior_public_section_source")
  endif()

  progress_projection_type(next_type "${json}" next_access next_access)
  if(NOT "${next_type}" STREQUAL "OBJECT")
    list(APPEND failures "docs/progress-projection.json: progress_projection next_access")
    set(next_phrase "")
  else()
    progress_projection_get(next_class "${json}" "next_access.class" next_access class)
    progress_projection_get(next_phrase "${json}" "next_access.prose_phrase" next_access prose_phrase)
    progress_projection_get(next_recorded "${json}" "next_access.recorded_for" next_access recorded_for)
    foreach(entry
        "class|${next_class}"
        "prose_phrase|${next_phrase}"
        "recorded_for|${next_recorded}")
      string(REPLACE "|" ";" parts "${entry}")
      list(GET parts 0 name)
      list(GET parts 1 value)
      if("${value}" STREQUAL "")
        list(APPEND failures "docs/progress-projection.json: progress_projection next_access.${name}")
      endif()
    endforeach()
    progress_projection_type(publish_type "${json}" "next_access.publishes_address"
      next_access publishes_address)
    if(NOT "${publish_type}" STREQUAL "BOOLEAN")
      list(APPEND failures "docs/progress-projection.json: progress_projection next_access.publishes_address")
    else()
      progress_projection_get(publish_value "${json}" "next_access.publishes_address"
        next_access publishes_address)
      if(publish_value)
        list(APPEND failures "docs/progress-projection.json: progress_projection next_access.publishes_address")
      endif()
    endif()
  endif()

  # The figures, read once from the projection so the prose is never compared to
  # a hard-coded constant.
  progress_projection_get(native_completed "${json}" "native_run.last_completed"
    native_run last_completed)
  progress_projection_get(native_changed "${json}" "native_run.last_changed"
    native_run last_changed)
  progress_projection_get(guest_completed "${json}" "guest_field_estimate.last_completed"
    guest_field_estimate last_completed)
  progress_projection_get(guest_changed "${json}" "guest_field_estimate.last_changed"
    guest_field_estimate last_changed)
  progress_projection_get(title_marker "${json}" "guest_field_estimate.title_marker"
    guest_field_estimate title_marker)
  progress_projection_get(playable_marker "${json}" "guest_field_estimate.playable_marker"
    guest_field_estimate playable_marker)
  progress_projection_get(fields_to_title "${json}" "guest_field_estimate.fields_to_title"
    guest_field_estimate fields_to_title)
  progress_projection_get(run_ticks "${json}" "units.run_ticks" units run_ticks)
  progress_projection_get(runs_measured "${json}" "units.runs_measured" units runs_measured)
  progress_projection_get(fields_measured "${json}" "units.fields_measured" units fields_measured)

  # The marked block is the canonical record: hash the raw block, then check the
  # figures and language on a whitespace-flattened copy (the digest is never over
  # the flattened copy).
  read_file("${root}" docs/reproducible-evidence.md evidence)
  block_of("${evidence}" measured-progress docs/reproducible-evidence.md block)
  string(SHA256 shown_digest "${block}")
  if(NOT "${shown_digest}" STREQUAL "${expected_digest}")
    list(APPEND failures "docs/reproducible-evidence.md: progress_section_digest")
  endif()
  string(REGEX REPLACE "[ \t\r\n]+" " " flat_block "${block}")

  progress_expect_figure("${flat_block}" docs/reproducible-evidence.md
    "last completed run is ([0-9]+)" native_run.last_completed "${native_completed}")
  progress_expect_figure("${flat_block}" docs/reproducible-evidence.md
    "last changed run is ([0-9]+)" native_run.last_changed "${native_changed}")
  progress_expect_figure("${flat_block}" docs/reproducible-evidence.md
    "title marker near guest field ([0-9]+)" guest_field_estimate.title_marker "${title_marker}")
  progress_expect_figure("${flat_block}" docs/reproducible-evidence.md
    "title marker is near guest field ([0-9]+)" guest_field_estimate.title_marker "${title_marker}")
  progress_expect_figure("${flat_block}" docs/reproducible-evidence.md
    "playable marker is at guest field ([0-9]+)" guest_field_estimate.playable_marker "${playable_marker}")
  progress_expect_figure("${flat_block}" docs/reproducible-evidence.md
    "about ([0-9,]+) guest fields beyond the last completed run"
    guest_field_estimate.fields_to_title "${fields_to_title}")
  progress_expect_figure("${flat_block}" docs/reproducible-evidence.md
    "over ([0-9]+) runs" units.runs_measured "${runs_measured}")
  progress_expect_figure("${flat_block}" docs/reproducible-evidence.md
    "([0-9,]+)-tick work budget" units.run_ticks "${run_ticks}")
  progress_expect_ratio("${flat_block}" docs/reproducible-evidence.md
    "([0-9]+[.][0-9][0-9]) guest fields per run" units.fields_per_run
    "${fields_measured}" "${runs_measured}")

  # Both run/guest-field pairs must be present and agree, so a lost or swapped
  # sentence fails instead of passing on the one that remains.
  set(saw_block_completed FALSE)
  set(saw_block_changed FALSE)
  string(REGEX MATCHALL "native run ([0-9]+) is about guest field ([0-9]+)" pairs "${flat_block}")
  foreach(pair IN LISTS pairs)
    string(REGEX MATCH "native run ([0-9]+) is about guest field ([0-9]+)" whole "${pair}")
    set(pair_run "${CMAKE_MATCH_1}")
    set(pair_field "${CMAKE_MATCH_2}")
    if("${pair_run}" STREQUAL "${native_completed}" AND "${pair_field}" STREQUAL "${guest_completed}")
      set(saw_block_completed TRUE)
    elseif("${pair_run}" STREQUAL "${native_changed}" AND "${pair_field}" STREQUAL "${guest_changed}")
      set(saw_block_changed TRUE)
    else()
      list(APPEND failures "docs/reproducible-evidence.md: progress_figure native_run_guest_field")
    endif()
  endforeach()
  if(NOT saw_block_completed)
    list(APPEND failures "docs/reproducible-evidence.md: progress_figure native_run_guest_field (missing)")
  endif()
  if(NOT saw_block_changed)
    list(APPEND failures "docs/reproducible-evidence.md: progress_figure native_run_guest_field (missing)")
  endif()

  set(block_phrases
      "131,072-tick work budget, not a guest field"
      "These figures are estimates derived from the measured ratio; a run is never subtracted from a guest field."
      "${next_phrase}"
      "no address or opcode is published"
      "no title-screen or playable claim is made")
  foreach(phrase IN LISTS block_phrases)
    if(NOT "${phrase}" STREQUAL "")
      progress_expect_phrase("${flat_block}" docs/reproducible-evidence.md "${phrase}")
    endif()
  endforeach()

  # The unmarked ## Measured progress section is compared by figure and language
  # only; it is not digest-covered.
  read_file("${root}" docs/supported.md page)
  string(FIND "${page}" "## Measured progress" section_begin)
  if(section_begin EQUAL -1)
    list(APPEND failures "docs/supported.md: progress_language ## Measured progress (missing)")
  else()
    string(SUBSTRING "${page}" ${section_begin} -1 section_rest)
    string(FIND "${section_rest}" "\n## " section_end)
    if(section_end EQUAL -1)
      set(section "${section_rest}")
    else()
      string(SUBSTRING "${section_rest}" 0 ${section_end} section)
    endif()
    string(REGEX REPLACE "[ \t\r\n]+" " " flat_page "${section}")

    progress_expect_figure("${flat_page}" docs/supported.md
      "last completed run is ([0-9]+)" native_run.last_completed "${native_completed}")
    progress_expect_figure("${flat_page}" docs/supported.md
      "last changed run is ([0-9]+)" native_run.last_changed "${native_changed}")
    progress_expect_figure("${flat_page}" docs/supported.md
      "title marker is near guest field ([0-9]+)" guest_field_estimate.title_marker "${title_marker}")
    progress_expect_figure("${flat_page}" docs/supported.md
      "title marker near guest field ([0-9]+)" guest_field_estimate.title_marker "${title_marker}")
    progress_expect_figure("${flat_page}" docs/supported.md
      "playable marker is at guest field ([0-9]+)" guest_field_estimate.playable_marker "${playable_marker}")
    progress_expect_figure("${flat_page}" docs/supported.md
      "about ([0-9,]+) guest fields beyond the last completed run"
      guest_field_estimate.fields_to_title "${fields_to_title}")
    progress_expect_figure("${flat_page}" docs/supported.md
      "([0-9,]+)-tick work budget" units.run_ticks "${run_ticks}")
    progress_expect_ratio("${flat_page}" docs/supported.md
      "measured ([0-9]+[.][0-9][0-9]) guest fields per run" units.fields_per_run
      "${fields_measured}" "${runs_measured}")

    set(saw_page_completed FALSE)
    set(saw_page_changed FALSE)
    string(REGEX MATCHALL "about guest field ([0-9]+) for native run ([0-9]+)" pairs "${flat_page}")
    foreach(pair IN LISTS pairs)
      string(REGEX MATCH "about guest field ([0-9]+) for native run ([0-9]+)" whole "${pair}")
      set(pair_field "${CMAKE_MATCH_1}")
      set(pair_run "${CMAKE_MATCH_2}")
      if("${pair_run}" STREQUAL "${native_completed}" AND "${pair_field}" STREQUAL "${guest_completed}")
        set(saw_page_completed TRUE)
      elseif("${pair_run}" STREQUAL "${native_changed}" AND "${pair_field}" STREQUAL "${guest_changed}")
        set(saw_page_changed TRUE)
      else()
        list(APPEND failures "docs/supported.md: progress_figure native_run_guest_field")
      endif()
    endforeach()
    if(NOT saw_page_completed)
      list(APPEND failures "docs/supported.md: progress_figure native_run_guest_field (missing)")
    endif()
    if(NOT saw_page_changed)
      list(APPEND failures "docs/supported.md: progress_figure native_run_guest_field (missing)")
    endif()

    string(REGEX MATCH "([0-9]+) fields over ([0-9]+) runs" whole "${flat_page}")
    if("${whole}" STREQUAL "")
      list(APPEND failures "docs/supported.md: progress_figure units.fields_measured (missing)")
    else()
      if(NOT "${CMAKE_MATCH_1}" STREQUAL "${fields_measured}")
        list(APPEND failures "docs/supported.md: progress_figure units.fields_measured")
      endif()
      if(NOT "${CMAKE_MATCH_2}" STREQUAL "${runs_measured}")
        list(APPEND failures "docs/supported.md: progress_figure units.runs_measured")
      endif()
    endif()

    set(page_phrases
        "131,072-tick work budget, not a guest field"
        "These are estimates derived from the measured ratio, not a renumbering of the run index."
        "${next_phrase}"
        "no address or opcode is published"
        "makes no title-screen or playable claim")
    foreach(phrase IN LISTS page_phrases)
      if(NOT "${phrase}" STREQUAL "")
        progress_expect_phrase("${flat_page}" docs/supported.md "${phrase}")
      endif()
    endforeach()
  endif()

  # A true claim flag is a claim even if the prose still says otherwise.
  progress_projection_type(claims_type "${json}" claims claims)
  if(NOT "${claims_type}" STREQUAL "OBJECT")
    list(APPEND failures "docs/progress-projection.json: progress_projection claims")
  else()
    foreach(claim title playable)
      progress_projection_type(claim_type "${json}" "claims.${claim}" claims ${claim})
      if(NOT "${claim_type}" STREQUAL "BOOLEAN")
        list(APPEND failures "docs/progress-projection.json: progress_projection claims.${claim}")
      else()
        progress_projection_get(claim_value "${json}" "claims.${claim}" claims ${claim})
        # CMake reads a JSON boolean false as OFF; a true claim is truthy.
        if(claim_value)
          list(APPEND failures "docs/progress-projection.json: progress_claim ${claim}")
        endif()
      endif()
    endforeach()
  endif()

  if(NOT "${failures}" STREQUAL "")
    string(REPLACE ";" ", " joined "${failures}")
    message(FATAL_ERROR "JW_EVIDENCE_GATE: progress projection disagrees: ${joined}")
  endif()
endfunction()

# The projection's own identity cannot silently rot: the milestone label must be
# a vX.Y string, the prior-digest chain must be a 64-character lowercase hex
# value and the prior source must name the measured-progress section. A missing,
# empty or malformed field fails with a named progress_projection <field> reason.
function(check_projection_identity root)
  set(failures "")
  read_file("${root}" docs/progress-projection.json json)

  progress_projection_get(milestone "${json}" milestone milestone)
  if(NOT "${milestone}" MATCHES "^v[0-9]+[.][0-9]+$")
    list(APPEND failures "docs/progress-projection.json: progress_projection milestone")
  endif()

  progress_projection_get(prior_digest "${json}" prior_projection_digest
    prior_projection_digest)
  string(LENGTH "${prior_digest}" prior_length)
  string(REGEX MATCH "^[0-9a-f]+$" prior_hex "${prior_digest}")
  if(NOT prior_length EQUAL 64 OR NOT "${prior_hex}" STREQUAL "${prior_digest}")
    list(APPEND failures "docs/progress-projection.json: progress_projection prior_projection_digest")
  endif()

  progress_projection_get(prior_source "${json}" prior_projection_source
    prior_projection_source)
  string(FIND "${prior_source}" "reproducible-evidence.md" source_at)
  if("${prior_source}" STREQUAL "" OR source_at EQUAL -1)
    list(APPEND failures "docs/progress-projection.json: progress_projection prior_projection_source")
  endif()

  if(NOT "${failures}" STREQUAL "")
    string(REPLACE ";" ", " joined "${failures}")
    message(FATAL_ERROR "JW_EVIDENCE_GATE: projection identity disagrees: ${joined}")
  endif()
endfunction()

# The public replay-budget, spent-count, verdict and advance phrases are bound to
# the projection's continuation object, so a future editor cannot change the
# prose, re-freeze the digest and keep the gate green while stating a false
# budget. Every expected value is read from the projection; a claimed spend is
# rejected outright. This check runs before check_progress_projection so a
# phrase mutated inside the marked block reports its named reason rather than the
# digest mismatch that block mutation would otherwise produce.
function(check_continuation_figures root)
  set(failures "")
  read_file("${root}" docs/progress-projection.json json)

  progress_projection_type(continuation_type "${json}" continuation continuation)
  if(NOT "${continuation_type}" STREQUAL "OBJECT")
    list(APPEND failures "docs/progress-projection.json: progress_projection continuation")
    string(REPLACE ";" ", " joined "${failures}")
    message(FATAL_ERROR "JW_EVIDENCE_GATE: continuation figures disagree: ${joined}")
  endif()

  progress_projection_get(verdict "${json}" "continuation.verdict" continuation verdict)
  progress_projection_get(replays_budget "${json}" "continuation.replays_budget"
    continuation replays_budget)
  progress_projection_get(stops_budget "${json}" "continuation.stops_budget"
    continuation stops_budget)
  progress_projection_get(replays_spent "${json}" "continuation.replays_spent"
    continuation replays_spent)
  progress_projection_get(stops_spent "${json}" "continuation.stops_spent"
    continuation stops_spent)
  progress_projection_get(fixes_spent "${json}" "continuation.fixes_spent"
    continuation fixes_spent)
  progress_projection_get(decode_fixes_spent "${json}" "continuation.decode_fixes_spent"
    continuation decode_fixes_spent)
  progress_projection_get(advance "${json}" "continuation.advance" continuation advance)

  # A claimed spend cannot pass as an unspent budget.
  foreach(field replays_spent stops_spent fixes_spent decode_fixes_spent)
    set(field_name "${field}")
    if(NOT "${${field_name}}" STREQUAL "0")
      list(APPEND failures "docs/progress-projection.json: continuation_spent")
    endif()
  endforeach()

  read_file("${root}" docs/reproducible-evidence.md evidence)
  block_of("${evidence}" measured-progress docs/reproducible-evidence.md block)
  string(REGEX REPLACE "[ \t\r\n]+" " " flat_block "${block}")

  read_file("${root}" docs/supported.md page)
  string(FIND "${page}" "## Measured progress" section_begin)
  if(section_begin EQUAL -1)
    list(APPEND failures "docs/supported.md: continuation_verdict (missing section)")
    set(flat_page "")
  else()
    string(SUBSTRING "${page}" ${section_begin} -1 section_rest)
    string(FIND "${section_rest}" "\n## " section_end)
    if(section_end EQUAL -1)
      set(section "${section_rest}")
    else()
      string(SUBSTRING "${section_rest}" 0 ${section_end} section)
    endif()
    string(REGEX REPLACE "[ \t\r\n]+" " " flat_page "${section}")
  endif()

  if(NOT "${verdict}" STREQUAL "")
    string(FIND "${flat_block}" "${verdict}" block_verdict_at)
    if(block_verdict_at EQUAL -1)
      list(APPEND failures "docs/reproducible-evidence.md: continuation_verdict")
    endif()
    string(FIND "${flat_page}" "${verdict}" page_verdict_at)
    if(page_verdict_at EQUAL -1)
      list(APPEND failures "docs/supported.md: continuation_verdict")
    endif()
  else()
    list(APPEND failures "docs/progress-projection.json: continuation_verdict")
  endif()

  continuation_expect_captures("${flat_block}" docs/reproducible-evidence.md
    "([0-9]+)-replay / ([0-9]+)-stop budget is unspent" continuation_budget
    "${replays_budget}" "${stops_budget}")
  continuation_expect_captures("${flat_page}" docs/supported.md
    "([0-9]+)-replay / ([0-9]+)-stop budget is unspent" continuation_budget
    "${replays_budget}" "${stops_budget}")
  continuation_expect_captures("${flat_block}" docs/reproducible-evidence.md
    "0 of ([0-9]+) replays, 0 of ([0-9]+) stops, ([0-9]+) fixes and ([0-9]+) decode fixes" continuation_spent
    "${replays_budget}" "${stops_budget}" "${fixes_spent}" "${decode_fixes_spent}")
  continuation_expect_captures("${flat_page}" docs/supported.md
    "0 of ([0-9]+) replays, 0 of ([0-9]+) stops, ([0-9]+) fixes and ([0-9]+) decode fixes" continuation_spent
    "${replays_budget}" "${stops_budget}" "${fixes_spent}" "${decode_fixes_spent}")

  if("${advance}" STREQUAL "")
    list(APPEND failures "docs/progress-projection.json: continuation_advance")
  else()
    string(FIND "${flat_block}" "${advance} advance, not progress" advance_at)
    if(advance_at EQUAL -1)
      list(APPEND failures "docs/reproducible-evidence.md: continuation_advance")
    endif()
    string(FIND "${flat_page}" "${advance} advance, not progress" page_advance_at)
    if(page_advance_at EQUAL -1)
      list(APPEND failures "docs/supported.md: continuation_advance")
    endif()
  endif()

  if(NOT "${failures}" STREQUAL "")
    string(REPLACE ";" ", " joined "${failures}")
    message(FATAL_ERROR "JW_EVIDENCE_GATE: continuation figures disagree: ${joined}")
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
  check_projection_identity("${root}")
  check_continuation_figures("${root}")
  check_progress_projection("${root}")
endfunction()

if(JW_MODE STREQUAL "check")
  run_checks("${JW_DOC_ROOT}")
  return()
endif()
run_checks("${JW_DOC_ROOT}")
