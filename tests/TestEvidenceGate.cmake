cmake_minimum_required(VERSION 3.20)
# Mutation controls for cmake/EvidenceGate.cmake.
#   JW_ROOT      repository root (required)
#   JW_TEST_DIR  scratch directory for the copied trees (required)
# Each control copies the checked files into a scratch root, changes one thing,
# and requires the gate to exit 1 with the JW_EVIDENCE_GATE: marker and the
# expected reason text. A control that does not change its input fails here.
if(NOT DEFINED JW_ROOT OR "${JW_ROOT}" STREQUAL "")
  message(FATAL_ERROR "JW_EVIDENCE_GATE: JW_ROOT is required")
endif()
if(NOT DEFINED JW_TEST_DIR OR "${JW_TEST_DIR}" STREQUAL "")
  message(FATAL_ERROR "JW_EVIDENCE_GATE: JW_TEST_DIR is required")
endif()

set(control_count 0)

# Copy the documents, corpus slices and evidence headers into a scratch root,
# preserving their relative paths, and return the root.
function(stage_tree name out)
  set(root "${JW_TEST_DIR}/evidence-gate/${name}")
  file(REMOVE_RECURSE "${root}")
  file(MAKE_DIRECTORY "${root}")
  file(COPY "${JW_ROOT}/README.md" DESTINATION "${root}")
  file(COPY "${JW_ROOT}/docs" DESTINATION "${root}")
  file(MAKE_DIRECTORY "${root}/tests")
  file(COPY "${JW_ROOT}/tests/data" DESTINATION "${root}/tests")
  foreach(header cpu_pairs.h cpu_breadth.h cpu_exceptions.h cpu_rows.h)
    file(COPY "${JW_ROOT}/tests/${header}" DESTINATION "${root}/tests")
  endforeach()
  set(${out} "${root}" PARENT_SCOPE)
endfunction()

# Run the gate over the scratch root and require exit 1 with the marker and the
# expected reason text.
function(require_gate_failure root expected)
  execute_process(COMMAND "${CMAKE_COMMAND}" "-DJW_ROOT=${JW_ROOT}" "-DJW_DOC_ROOT=${root}" "-DJW_MODE=check"
      -P "${JW_ROOT}/cmake/EvidenceGate.cmake"
    RESULT_VARIABLE result OUTPUT_QUIET ERROR_VARIABLE errors)
  if(NOT result STREQUAL "1")
    message(FATAL_ERROR "JW_EVIDENCE_GATE: control exited ${result}, expected 1: ${errors}")
  endif()
  string(REGEX REPLACE "[ \n\t]+" " " errors "${errors}")
  string(FIND "${errors}" "JW_EVIDENCE_GATE:" marker)
  string(FIND "${errors}" "${expected}" reason)
  if(marker EQUAL -1 OR reason EQUAL -1)
    message(FATAL_ERROR "JW_EVIDENCE_GATE: control failed without '${expected}': ${errors}")
  endif()
endfunction()

# Replace one string in a copied file and require the gate to fail.
function(control name file find replace expected)
  stage_tree("${name}" root)
  file(READ "${root}/${file}" before)
  # Match read_file's CRLF normalization so a find string ending in "\n" also
  # matches on a CRLF checkout.
  string(REPLACE "\r\n" "\n" before "${before}")
  string(REPLACE "${find}" "${replace}" after "${before}")
  if(after STREQUAL before)
    message(FATAL_ERROR "JW_EVIDENCE_GATE: control ${name} did not change ${file}")
  endif()
  file(WRITE "${root}/${file}" "${after}")
  require_gate_failure("${root}" "${expected}")
  math(EXPR count "${control_count} + 1")
  set(control_count ${count} PARENT_SCOPE)
endfunction()

# Append bytes to a copied file (a binary corpus slice) and require a failure.
function(control_append name file bytes expected)
  stage_tree("${name}" root)
  file(APPEND "${root}/${file}" "${bytes}")
  require_gate_failure("${root}" "${expected}")
  math(EXPR count "${control_count} + 1")
  set(control_count ${count} PARENT_SCOPE)
endfunction()

# The independent native-contract figure drifts from the committed block.
control(doc-line docs/native-contract.md "32,359" "32,360" "docs/native-contract.md")
# One corpus byte changes, so its SHA-256 no longer matches the recorded row.
control_append(corpus-byte tests/data/m68000-breadth-1.bin "X" "for tests/data/m68000-breadth-1.bin, but the file is")
# One pair row is removed, so the row count no longer matches the block.
control(row-line tests/cpu_pairs.h "    {\"addal An,An\", 0xf1f8, 0xd1c8, 1},\n" "" "row parity")
# The canonical run-metric definition is mutated, so the term check fails.
control(metric-definition docs/reproducible-evidence.md
  "\"Last completed run\" is the highest run index the replay finished."
  "\"Last completed run\" is the highest run index the replay reached."
  "reproducible-evidence.md")
# A guest-field marker is compared to a bare run index, so the unlike-unit
# change detector fails.
control(metric-unlike-units docs/reproducible-evidence.md
  "both are beyond the estimated guest field 591 for the last completed run"
  "both are beyond the last completed run (222)"
  "a guest-field marker is compared to a bare run index")
# A stale figure in the canonical marked block: 222 -> 223 fails the projection
# figure check (the changed block also moves the digest, but progress_figure is
# the named reason under test).
control(progress-figure docs/reproducible-evidence.md
  "last completed run is 222" "last completed run is 223"
  "progress_figure")
# The block changes inside the marked section without a gated phrase or figure
# changing, so only the frozen digest catches it.
control(progress-digest-drift docs/reproducible-evidence.md
  "does not establish\ncycle accuracy"
  "does not establish\ncycle fidelity"
  "progress_section_digest")
# The frozen digest itself is wrong, so it cannot match the recomputed block.
control(progress-digest-field docs/progress-projection.json
  "50f362edc5d35adf97ab9fffe16f993959d10f21a3b1948b148c90d3ae2bbcbd"
  "0000000000000000000000000000000000000000000000000000000000000000"
  "progress_section_digest")
# A true title claim is rejected even though the prose still says otherwise.
control(progress-claim docs/progress-projection.json
  "\"title\": false" "\"title\": true"
  "progress_claim")
# The run-as-field language is removed from the supported page, so the
# projection's language requirement fails with its own named reason.
control(progress-language docs/supported.md
  "131,072-tick work budget, not a guest field"
  "131,072-tick work budget, not a field"
  "progress_language")

message(STATUS "JW_EVIDENCE_GATE: ${control_count} controls ran")
