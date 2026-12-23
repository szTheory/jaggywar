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
# expected reason text. Any additional argument is a text that must NOT appear,
# so a control can prove it failed for the reason it names.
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
  foreach(forbidden IN LISTS ARGN)
    string(FIND "${errors}" "${forbidden}" at)
    if(NOT at EQUAL -1)
      message(FATAL_ERROR "JW_EVIDENCE_GATE: control failed for '${forbidden}' as well: ${errors}")
    endif()
  endforeach()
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

# Mutate the marked block, re-freeze prior_public_section_digest to the new
# block, and require the named reason. This proves a figure is bound
# independently of the frozen digest.
function(control_block_refrozen name find replace expected)
  stage_tree("${name}" root)
  file(READ "${root}/docs/reproducible-evidence.md" before)
  string(REPLACE "\r\n" "\n" before "${before}")
  string(REPLACE "${find}" "${replace}" after "${before}")
  if(after STREQUAL before)
    message(FATAL_ERROR "JW_EVIDENCE_GATE: control ${name} did not change docs/reproducible-evidence.md")
  endif()
  file(WRITE "${root}/docs/reproducible-evidence.md" "${after}")
  set(opener "<!-- jw:measured-progress:begin -->\n")
  set(closer "<!-- jw:measured-progress:end -->")
  string(FIND "${after}" "${opener}" begin)
  string(FIND "${after}" "${closer}" end)
  if(begin EQUAL -1 OR end EQUAL -1 OR end LESS begin)
    message(FATAL_ERROR "JW_EVIDENCE_GATE: control ${name} lost the measured-progress block")
  endif()
  string(LENGTH "${opener}" opener_length)
  math(EXPR start "${begin} + ${opener_length}")
  math(EXPR length "${end} - ${start}")
  string(SUBSTRING "${after}" ${start} ${length} block)
  string(SHA256 new_digest "${block}")
  file(READ "${root}/docs/progress-projection.json" json)
  string(JSON old_digest GET "${json}" prior_public_section_digest)
  string(REPLACE "${old_digest}" "${new_digest}" json "${json}")
  file(WRITE "${root}/docs/progress-projection.json" "${json}")
  # The digest now matches, so only the figure check may fail.
  require_gate_failure("${root}" "${expected}" "progress_section_digest")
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
  "c5e5953929f695924ea22d7b19a9756b7f7ce615774a71ed486edc78f13b1874"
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
# A stale replay-budget figure in the marked block no longer equals the
# projection's continuation budget.
control(continuation-budget docs/reproducible-evidence.md
  "2-replay / 2-stop budget is unspent" "3-replay / 2-stop budget is unspent"
  "continuation_budget")
# A nonzero spent count cannot pass as an unspent budget.
control(continuation-spent docs/progress-projection.json
  "\"replays_spent\": 0" "\"replays_spent\": 1"
  "continuation_spent")
# The block's verdict no longer matches the projection's continuation verdict.
control(continuation-verdict docs/reproducible-evidence.md
  "capability-only" "authorized"
  "continuation_verdict")
# An empty milestone label fails the projection identity check.
control(projection-milestone docs/progress-projection.json
  "\"milestone\": \"v0.20\"" "\"milestone\": \"\""
  "progress_projection milestone")
# A malformed prior-projection digest fails the projection identity check.
control(projection-prior-digest docs/progress-projection.json
  "beb54358d22ba85193ee9d2ccb18a95e6afaa720f96b5494db7e40ff8e017cdd" "x"
  "progress_projection prior_projection_digest")
# The public page's zero-field advance phrase is bound: changing it fails even
# though the page is not digest-covered.
control(continuation-page-advance docs/supported.md
  "zero-field advance, not progress" "two-field advance, not progress"
  "continuation_advance")
# The block's "title marker is near" occurrence is bound independently of the
# frozen digest: change the figure, re-freeze the digest, and the figure check
# still fails.
control_block_refrozen(title-marker-block
  "title marker is near guest field 1838" "title marker is near guest field 9999"
  "progress_figure")
# The page's "title marker near" occurrence is bound: the page is not
# digest-covered, so only the figure check can catch the change.
control(title-marker-page docs/supported.md
  "the title marker near guest field 1838" "the title marker near guest field 9999"
  "progress_figure")

message(STATUS "JW_EVIDENCE_GATE: ${control_count} controls ran")
