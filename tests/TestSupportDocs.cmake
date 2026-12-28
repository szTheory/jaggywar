cmake_minimum_required(VERSION 3.20)
# Checks on the public support page and the development guide.
#   JW_SOURCE_DIR  repository root (required)
#   JW_TEST_DIR    scratch directory for the controls (required unless JW_MODE is check)
#   JW_DOC_ROOT    root holding the files to check (default JW_SOURCE_DIR)
#   JW_MODE        check runs only the checks on JW_DOC_ROOT; otherwise the checks
#                  run on the source tree and then every control runs
# Every failure reports a JW_DOCS: marker on stderr.
if(NOT DEFINED JW_SOURCE_DIR OR "${JW_SOURCE_DIR}" STREQUAL "")
  message(FATAL_ERROR "JW_DOCS: JW_SOURCE_DIR is required")
endif()
if(NOT DEFINED JW_DOC_ROOT OR "${JW_DOC_ROOT}" STREQUAL "")
  set(JW_DOC_ROOT "${JW_SOURCE_DIR}")
endif()
if(NOT DEFINED JW_MODE)
  set(JW_MODE "full")
endif()
if(NOT JW_MODE STREQUAL "check" AND (NOT DEFINED JW_TEST_DIR OR "${JW_TEST_DIR}" STREQUAL ""))
  message(FATAL_ERROR "JW_DOCS: JW_TEST_DIR is required")
endif()

function(read_doc root relative out)
  if(NOT EXISTS "${root}/${relative}")
    message(FATAL_ERROR "JW_DOCS: ${relative} is missing")
  endif()
  file(READ "${root}/${relative}" text)
  set(${out} "${text}" PARENT_SCOPE)
endfunction()

function(require_term text term where)
  string(FIND "${text}" "${term}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "JW_DOCS: ${where} does not contain '${term}'")
  endif()
endfunction()

function(forbid_term text term where)
  string(FIND "${text}" "${term}" at)
  if(NOT at EQUAL -1)
    message(FATAL_ERROR "JW_DOCS: ${where} contains '${term}'")
  endif()
endfunction()

# The text of a "## heading" section up to the next "## " heading (or the end).
function(section_of text heading where out)
  set(marker "\n## ${heading}\n")
  string(FIND "${text}" "${marker}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "JW_DOCS: ${where} has no section '## ${heading}'")
  endif()
  string(LENGTH "${marker}" marker_length)
  math(EXPR start "${at} + ${marker_length}")
  string(SUBSTRING "${text}" ${start} -1 rest)
  string(FIND "${rest}" "\n## " next)
  if(NOT next EQUAL -1)
    string(SUBSTRING "${rest}" 0 ${next} rest)
  endif()
  set(${out} "${rest}" PARENT_SCOPE)
endfunction()

# The support boundary: what is in and what is out, not how it is worded.
function(check_support_page root)
  read_doc("${root}" docs/supported.md page)
  # heading|term under Supported|term under Not supported
  foreach(entry
      "Boot and content|development direct load|retail boot"
      "Video standard|Profile 5|PAL|NTSC"
      "Cartridge and EEPROM|EEPROM|cartridge decoding"
      "Controls|logical|analog"
      "Accessories and expansions|none|Jaguar CD"
      "Graphics and audio hardware|JERRY|DSP"
      "The 68000 CPU|profile 4|JW_FAULT_UNSUPPORTED_OPCODE"
      "Hosts and platforms|macOS|Windows"
      "Profile 6 policy boot|raw cartridge image|retail boot|firmware|object-list video|persistent media|snapshots|libretro|title, playable or compatibility|insufficient evidence")
    string(REPLACE "|" ";" words "${entry}")
    list(POP_FRONT words heading supported)
    set(where "docs/supported.md section '${heading}'")
    section_of("${page}" "${heading}" docs/supported.md body)
    string(FIND "${body}" "**Supported:**" from)
    string(FIND "${body}" "**Not supported:**" to)
    if(from EQUAL -1 OR NOT to GREATER from)
      message(FATAL_ERROR "JW_DOCS: ${where} needs '**Supported:**' then '**Not supported:**'")
    endif()
    string(SUBSTRING "${body}" 0 ${to} inside)
    string(SUBSTRING "${body}" ${to} -1 outside)
    collapse_whitespace("${inside}" inside)
    collapse_whitespace("${outside}" outside)
    require_term("${inside}" "${supported}" "${where}, supported part")
    foreach(word IN LISTS words)
      require_term("${outside}" "${word}" "${where}, not-supported part")
    endforeach()
  endforeach()

  read_doc("${root}" README.md readme)
  require_term("${readme}" "docs/supported.md" README.md)

  read_doc("${root}" docs/development-guest.md guide)
  foreach(private .planning /Users/ .local/ "Application Support")
    forbid_term("${page}" "${private}" docs/supported.md)
    forbid_term("${guide}" "${private}" docs/development-guest.md)
  endforeach()
endfunction()

# The text between an opening marker and the first ")" after it.
function(list_after text opener where out)
  string(FIND "${text}" "${opener}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "JW_DOCS: ${where} has no '${opener}' list")
  endif()
  string(LENGTH "${opener}" opener_length)
  math(EXPR start "${at} + ${opener_length}")
  string(SUBSTRING "${text}" ${start} -1 rest)
  string(FIND "${rest}" ")" close)
  string(SUBSTRING "${rest}" 0 ${close} rest)
  set(${out} "${rest}" PARENT_SCOPE)
endfunction()

# Every installed docs page must be named by both closed package allowlists.
function(check_allowlists root)
  file(GLOB pages RELATIVE "${root}/docs" "${root}/docs/*.md")
  read_doc("${root}" cmake/PrepareLocalArtifact.cmake local)
  read_doc("${root}" cmake/PrepareGameplayArtifact.cmake gameplay)
  list_after("${local}" "share/doc/jaggywar/(" cmake/PrepareLocalArtifact.cmake local_group)
  string(REPLACE "|" ";" local_names "${local_group}")
  list_after("${gameplay}" "foreach(name direct-load" cmake/PrepareGameplayArtifact.cmake gameplay_rest)
  string(REPLACE " " ";" gameplay_names "direct-load${gameplay_rest}")
  foreach(page IN LISTS pages)
    get_filename_component(name "${page}" NAME_WE)
    # CMakeLists.txt installs docs/ without these two (the EXCLUDE patterns).
    if(name STREQUAL "native-play" OR name STREQUAL "libretro")
      continue()
    endif()
    if(NOT name IN_LIST local_names)
      message(FATAL_ERROR "JW_DOCS: ${name} is not in the installed-file allowlist of cmake/PrepareLocalArtifact.cmake")
    endif()
    if(NOT name IN_LIST gameplay_names)
      message(FATAL_ERROR "JW_DOCS: ${name} is not in the core member list of cmake/PrepareGameplayArtifact.cmake")
    endif()
  endforeach()
endfunction()

# The development guide: licence facts, recorded identities and a build block
# that matches the script.
function(check_guide root)
  read_doc("${root}" docs/development-guest.md guide)
  string(FIND "${guide}" "\n## " first_heading)
  string(SUBSTRING "${guide}" 0 ${first_heading} intro)
  foreach(term MIT-0 libgcc "Runtime Library Exception")
    require_term("${intro}" "${term}" "docs/development-guest.md intro")
  endforeach()

  # The spec is the record; the guide must not show different identities.
  include("${root}/fixtures/development/exceptions.cmake")
  section_of("${guide}" "Exceptions guest" docs/development-guest.md exceptions)
  foreach(kind SOURCE LAYOUT HEX RAW ENVELOPE)
    require_term("${exceptions}" "${JW_GUEST_${kind}_SHA256}" "docs/development-guest.md exceptions guest section")
  endforeach()

  string(FIND "${guide}" "\n### Build and link\n" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "JW_DOCS: docs/development-guest.md has no '### Build and link' section")
  endif()
  string(SUBSTRING "${guide}" ${at} -1 block)
  string(FIND "${block}" "\n### Run\n" end)
  if(end EQUAL -1)
    message(FATAL_ERROR "JW_DOCS: docs/development-guest.md has no '### Run' section after the build block")
  endif()
  string(SUBSTRING "${block}" 0 ${end} block)
  set(block_name "docs/development-guest.md Build and link block")
  # Every option the script passes between its start-file note and the size line.
  read_doc("${root}" tools/rebuild-compiled-guest.sh script)
  string(FIND "${script}" "# The start files use jagc syntax" from)
  string(FIND "${script}" "size=$(" to)
  if(from EQUAL -1 OR to EQUAL -1 OR to LESS from)
    message(FATAL_ERROR "JW_DOCS: tools/rebuild-compiled-guest.sh no longer has its build section")
  endif()
  math(EXPR length "${to} - ${from}")
  string(SUBSTRING "${script}" ${from} ${length} build)
  string(REGEX MATCHALL "(^|[ \t\"])--?[A-Za-z][A-Za-z0-9=_.+-]*" tokens "${build}")
  set(flags "")
  foreach(token IN LISTS tokens)
    string(REGEX REPLACE "^[ \t\"]" "" token "${token}")
    list(APPEND flags "${token}")
  endforeach()
  list(REMOVE_DUPLICATES flags)
  list(LENGTH flags flag_count)
  if(flag_count LESS 15)
    message(FATAL_ERROR "JW_DOCS: only ${flag_count} options found in tools/rebuild-compiled-guest.sh")
  endif()
  foreach(flag IN LISTS flags)
    require_term("${block}" "${flag}" "${block_name}")
  endforeach()
endfunction()

# The first line beginning "| ${field} |" in text, up to the next newline.
function(require_table_row text field where out)
  set(needle "| ${field} |")
  string(FIND "${text}" "\n${needle}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "JW_DOCS: ${where} has no row '${field}'")
  endif()
  math(EXPR start "${at} + 1")
  string(SUBSTRING "${text}" ${start} -1 rest)
  string(FIND "${rest}" "\n" next)
  if(next EQUAL -1)
    set(row "${rest}")
  else()
    string(SUBSTRING "${rest}" 0 ${next} row)
  endif()
  set(${out} "${row}" PARENT_SCOPE)
endfunction()

# One table row must carry both the label and the rejected alternative.
function(require_row_terms text field label rejected where)
  require_table_row("${text}" "${field}" "${where}" row)
  require_term("${row}" "${label}" "${where} row '${field}'")
  require_term("${row}" "${rejected}" "${where} row '${field}'")
endfunction()

# The first line beginning "| " in text that contains name, up to the next newline.
function(require_class_row text name where out)
  set(rest "${text}")
  while(TRUE)
    string(FIND "${rest}" "${name}" at)
    if(at EQUAL -1)
      message(FATAL_ERROR "JW_DOCS: ${where} has no class row '${name}'")
    endif()
    string(SUBSTRING "${rest}" 0 ${at} before)
    string(FIND "${before}" "\n" last_nl REVERSE)
    if(last_nl EQUAL -1)
      set(line_start 0)
    else()
      math(EXPR line_start "${last_nl} + 1")
    endif()
    string(SUBSTRING "${rest}" ${line_start} -1 tail)
    string(FIND "${tail}" "\n" line_end)
    if(line_end EQUAL -1)
      set(line "${tail}")
    else()
      string(SUBSTRING "${tail}" 0 ${line_end} line)
    endif()
    string(FIND "${line}" "| " prefix)
    if(prefix EQUAL 0)
      set(${out} "${line}" PARENT_SCOPE)
      return()
    endif()
    math(EXPR next "${at} + 1")
    string(SUBSTRING "${rest}" ${next} -1 rest)
  endwhile()
endfunction()

# Collapse runs of whitespace to one space, for prose term checks that may
# wrap across a line. Table row lookups keep the raw text.
function(collapse_whitespace text out)
  string(REGEX REPLACE "[ \t\r\n]+" " " flat "${text}")
  set(${out} "${flat}" PARENT_SCOPE)
endfunction()

# Every match of shape, whose only digits are the figure, must equal expected,
# and the shape must match at least once. Commas are ignored.
function(require_figure flat shape figure expected)
  string(REGEX MATCHALL "${shape}" matches "${flat}")
  if(matches STREQUAL "")
    message(FATAL_ERROR "JW_DOCS: budget figure '${figure}' is not stated in docs/policy-boot.md")
  endif()
  foreach(match IN LISTS matches)
    string(REGEX REPLACE "[^0-9]" "" value "${match}")
    if(NOT value EQUAL expected)
      message(FATAL_ERROR "JW_DOCS: budget figure '${figure}' is ${value}, expected ${expected}")
    endif()
  endforeach()
endfunction()

# The published run-budget figures, bound to exact values: the per-call cap to
# the public header, the others to the constants stated here.
function(check_budget_figures root page)
  read_doc("${root}" include/jaggywar/jaggywar.h header)
  if(NOT header MATCHES "JW_MAX_WORK_STEPS[ \t]+UINT32_C\\(([0-9]+)\\)")
    message(FATAL_ERROR "JW_DOCS: budget figure 'per-call cap' has no JW_MAX_WORK_STEPS definition in include/jaggywar/jaggywar.h")
  endif()
  set(per_call "${CMAKE_MATCH_1}")
  set(total 4000000)
  set(minutes 30)
  set(replays 1)
  set(fixes 0)

  collapse_whitespace("${page}" flat)
  require_figure("${flat}" "bounded at [0-9][0-9,]* work steps" "total steps" ${total})
  require_figure("${flat}" "reaching [0-9][0-9,]*" "total steps" ${total})
  require_figure("${flat}" "reached [0-9][0-9,]*" "total steps" ${total})
  require_figure("${flat}" "JW_MAX_WORK_STEPS` is [0-9][0-9,]*" "per-call cap" ${per_call})
  require_figure("${flat}" "[0-9][0-9,]*-minute" "wall-clock minutes" ${minutes})
  require_figure("${flat}" "[0-9][0-9,]* replays?" "replays" ${replays})
  require_figure("${flat}" "[0-9][0-9,]* fix(es)?" "fixes" ${fixes})

  string(FIND "${flat}" "against one replay" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "JW_DOCS: budget figure 'reproducibility replay count' no longer reads 'against one replay'")
  endif()
  string(FIND "${flat}" "four times the per-call cap" at)
  math(EXPR headroom "4 * ${per_call}")
  if(at EQUAL -1 OR NOT total EQUAL headroom)
    message(FATAL_ERROR "JW_DOCS: budget figure 'headroom multiple' is not 'four times the per-call cap'")
  endif()

  # Any other comma-grouped integer on the page is one of the two step figures.
  string(REGEX MATCHALL "[0-9]+(,[0-9][0-9][0-9])+" grouped "${flat}")
  foreach(match IN LISTS grouped)
    string(REPLACE "," "" value "${match}")
    if(NOT value EQUAL total AND NOT value EQUAL per_call)
      message(FATAL_ERROR "JW_DOCS: budget figure 'other grouped integer' is ${value}, expected ${total} or ${per_call}")
    endif()
  endforeach()
endfunction()

# The profile-6 policy-boot contract: reset source, provenance labels, the
# field-by-field entry state, the divergence table, the budget, the ten-outcome
# classification, the prediction and the rights mechanism. Section-scoped and
# per-row, so a deleted label, alternative, row or cell fails the check.
function(check_policy_boot root)
  read_doc("${root}" docs/policy-boot.md page)
  # A private locator fails here first, so a mutation is reported by the forbid
  # rather than masked by the H1 or a section check.
  foreach(private .planning /Users/ .local/ "Application Support")
    forbid_term("${page}" "${private}" docs/policy-boot.md)
  endforeach()
  # The title carries the label. This page states real reset mechanics, so it has
  # no phrase ban.
  require_term("${page}" "# Policy boot (profile 6)" docs/policy-boot.md)

  section_of("${page}" "The reset source" docs/policy-boot.md reset_source)
  collapse_whitespace("${reset_source}" reset_flat)
  set(reset_where "docs/policy-boot.md section 'The reset source'")
  foreach(term $000000 $000004 $E00000 $E00004 "boot ROM" shadowed undocumented Documented Policy $802000 third-party)
    require_term("${reset_flat}" "${term}" "${reset_where}")
  endforeach()

  section_of("${page}" "Provenance labels" docs/policy-boot.md provenance)
  collapse_whitespace("${provenance}" provenance_flat)
  set(provenance_where "docs/policy-boot.md section 'Provenance labels'")
  foreach(entry
      "Documented::a primary manual"
      "Policy::a stated emulator choice"
      "Third-party::cited but not authoritative"
      "Conventional::widely reported with no primary source"
      "Existing reset behaviour::an observation about the model"
      "Existing behaviour, stated::named here rather than newly specified"
      "Structural::absent by construction")
    string(REPLACE "::" ";" pair "${entry}")
    list(GET pair 0 label)
    list(GET pair 1 definition)
    require_term("${provenance_flat}" "${label}" "${provenance_where}")
    require_term("${provenance_flat}" "${definition}" "${provenance_where}")
  endforeach()

  section_of("${page}" "The policy entry state" docs/policy-boot.md entry_state)
  collapse_whitespace("${entry_state}" entry_flat)
  set(entry_where "docs/policy-boot.md section 'The policy entry state'")
  foreach(term $802000 $1FFFFC $2700 $4000 $2000 $800404 "A0 = start" handoff absent
      "vector table" zeroed RAM cleared "synthetic PIT" "development=1" "exceptions=1"
      "Phase 67" "raw cartridge")
    require_term("${entry_flat}" "${term}" "${entry_where}")
  endforeach()

  # Every entry-state row carries its label and rejected alternative, by a
  # per-row lookup rather than a loose term anywhere in the section.
  set(entry_rows
    "PC::program start adopted as policy::$800404"
    "SSP::Atari development-system recommendation::$4000"
    "SR::68000 documented reset SR::$2000"
    "D0-D7::matches existing reset::undefined at 68000 reset"
    "A0-A6::matches existing reset::A0 = start"
    "USP::Policy::unspecified"
    "vector table::Policy::boot-ROM or DRAM vectors"
    "RAM::Existing reset behaviour::boot-ROM residue"
    "devices::Existing reset behaviour::boot-ROM-initialised"
    "synthetic PIT::Existing behaviour, stated::real TOM timer"
    "handoff::Structural::JWH handoff container")
  foreach(entry IN LISTS entry_rows)
    string(REPLACE "::" ";" parts "${entry}")
    list(GET parts 0 field)
    list(GET parts 1 label)
    list(GET parts 2 rejected)
    require_row_terms("${entry_state}" "${field}" "${label}" "${rejected}" "${entry_where}")
    require_table_row("${entry_state}" "${field}" "${entry_where}" row)
    string(REGEX REPLACE "[^|]" "" pipes "${row}")
    string(LENGTH "${pipes}" pipe_count)
    if(NOT pipe_count EQUAL 6)
      message(FATAL_ERROR "JW_DOCS: docs/policy-boot.md entry-state row '${field}' must have 5 cells")
    endif()
  endforeach()

  # Table shape: exactly eleven data rows after the header and separator.
  set(header "| Field | Policy value | Label | Basis | Rejected alternative |")
  string(FIND "${entry_state}" "${header}" header_at)
  if(header_at EQUAL -1)
    message(FATAL_ERROR "JW_DOCS: docs/policy-boot.md has no entry-state table header")
  endif()
  string(SUBSTRING "${entry_state}" ${header_at} -1 table_rest)
  string(FIND "${table_rest}" "\n\n" table_end)
  if(table_end EQUAL -1)
    set(table_block "${table_rest}")
  else()
    string(SUBSTRING "${table_rest}" 0 ${table_end} table_block)
  endif()
  string(REGEX MATCHALL "\n\\| " data_row_starts "${table_block}")
  list(LENGTH data_row_starts data_rows)
  if(NOT data_rows EQUAL 11)
    message(FATAL_ERROR "JW_DOCS: docs/policy-boot.md entry-state table has ${data_rows} rows, expected 11")
  endif()

  section_of("${page}" "Known divergences from a real handover" docs/policy-boot.md divergence)
  collapse_whitespace("${divergence}" divergence_flat)
  set(divergence_where "docs/policy-boot.md section 'Known divergences from a real handover'")
  foreach(term $4000 $2000 "A0 = start" boot_state_divergence "synthetic PIT" $100 MEMCON1 I2S)
    require_term("${divergence_flat}" "${term}" "${divergence_where}")
  endforeach()
  # Every divergence is its own row, so deleting one is a failure rather than a
  # loss that the surviving terms mask; and the table is closed at eight rows.
  foreach(name "Stack pointer" "Status register" "A0" "Boot ROM" "Normal-path device state" "Memory map" "Vector table" "Timer")
    require_table_row("${divergence}" "${name}" "${divergence_where}" divergence_row)
  endforeach()
  # Eight data rows plus the header row; a ninth difference is refused too.
  string(REGEX MATCHALL "\n[|] [A-Za-z0-9]" divergence_rows "${divergence}")
  list(LENGTH divergence_rows divergence_row_count)
  if(NOT divergence_row_count EQUAL 9)
    message(FATAL_ERROR "JW_DOCS: ${divergence_where} has ${divergence_row_count} table rows, expected 8 data rows and a header")
  endif()

  section_of("${page}" "Bounded run: budget and stopping rules" docs/policy-boot.md budget)
  collapse_whitespace("${budget}" budget_flat)
  set(budget_where "docs/policy-boot.md section 'Bounded run: budget and stopping rules'")
  foreach(term 4,000,000 30-minute "1 replay" "0 fixes" "across calls" JW_MAX_WORK_STEPS
      1,000,000 JW_LIMIT_EXCEEDED JW_STOP_OUTPUT JW_STOP_BUDGET yield "insufficient evidence"
      "second replay is outside the budget" "not a record of what the run enforced"
      "stopped before guest execution")
    require_term("${budget_flat}" "${term}" "${budget_where}")
  endforeach()

  section_of("${page}" "Blocker classification (ten outcomes)" docs/policy-boot.md classes)
  collapse_whitespace("${classes}" classes_flat)
  set(classes_where "docs/policy-boot.md section 'Blocker classification (ten outcomes)'")
  set(class_names
    "Content-admission refusal"
    "Missing instruction"
    "Device access refused"
    "Mapping error"
    "Exception taken to an uninitialized vector"
    "Entry-state divergence"
    "Exception/user-mode model not enabled"
    "Policy-configuration gap"
    "Missing-device wait"
    "Insufficient evidence")
  foreach(name IN LISTS class_names)
    require_term("${classes_flat}" "${name}" "${classes_where}")
  endforeach()
  require_term("${classes_flat}" "JW_STOP_WAITING" "${classes_where}")

  # Count the decisions before the per-row loop, so a mutated decision reports
  # the count rather than a row-shape failure.
  string(REGEX MATCHALL "Stop[.]" decisions "${classes}")
  list(LENGTH decisions decision_count)
  # The table is closed at ten data rows. Counting the decision word alone would
  # let an eleventh row through whenever it words its decision differently, so the
  # row count is checked too: every class row begins "| <number> |".
  string(REGEX MATCHALL "\n[|] [0-9]+ [|]" class_rows "${classes}")
  list(LENGTH class_rows class_row_count)
  if(NOT class_row_count EQUAL 10)
    message(FATAL_ERROR "JW_DOCS: docs/policy-boot.md classification has ${class_row_count} rows, expected 10")
  endif()
  # Exactly ten: a closure claim fails by addition as well as by omission, so an
  # eleventh class row must be refused rather than accepted as "at least ten".
  if(NOT decision_count EQUAL 10)
    message(FATAL_ERROR "JW_DOCS: docs/policy-boot.md classification has ${decision_count} decisions, expected 10")
  endif()
  foreach(name IN LISTS class_names)
    require_class_row("${classes}" "${name}" "${classes_where}" row)
    string(REGEX REPLACE "[^|]" "" pipes "${row}")
    string(LENGTH "${pipes}" pipe_count)
    set(row_ok TRUE)
    if(NOT pipe_count EQUAL 6)
      set(row_ok FALSE)
    else()
      string(REGEX MATCH "[|][[:space:]]*[|]" empty_cell "${row}")
      if(NOT empty_cell STREQUAL "")
        set(row_ok FALSE)
      endif()
    endif()
    string(FIND "${row}" "Stop." stop_at)
    if(NOT row_ok OR stop_at EQUAL -1)
      message(FATAL_ERROR "JW_DOCS: docs/policy-boot.md class '${name}' row must have 5 non-empty cells")
    endif()
  endforeach()

  section_of("${page}" "Non-blocker outcomes" docs/policy-boot.md non_blocker)
  collapse_whitespace("${non_blocker}" non_blocker_flat)
  require_term("${non_blocker_flat}" "non-blocker" "docs/policy-boot.md section 'Non-blocker outcomes'")

  section_of("${page}" "Predicted first blocker" docs/policy-boot.md prediction)
  collapse_whitespace("${prediction}" prediction_flat)
  set(prediction_where "docs/policy-boot.md section 'Predicted first blocker'")
  foreach(term "Primary:" "Runner-up:" boot_state_divergence "prediction is untested")
    require_term("${prediction_flat}" "${term}" "${prediction_where}")
  endforeach()

  section_of("${page}" "Rights position and enforcement" docs/policy-boot.md rights)
  collapse_whitespace("${rights}" rights_flat)
  set(rights_where "docs/policy-boot.md section 'Rights position and enforcement'")
  foreach(term "No boot ROM" "no firmware" signature checksum tools/check-public-tree
      tools/public-tree-allowlist.txt "1 MiB" NUL)
    require_term("${rights_flat}" "${term}" "${rights_where}")
  endforeach()

  read_doc("${root}" docs/supported.md supported)
  require_term("${supported}" "policy-boot.md" docs/supported.md)

  check_budget_figures("${root}" "${page}")
endfunction()

# Profile-6 claim text carries the policy-boot label and neither reset phrasing,
# judged on ASCII-lowercased text with whitespace collapsed.
function(require_policy_boot_wording text where)
  string(TOLOWER "${text}" lower)
  collapse_whitespace("${lower}" flat)
  require_term("${flat}" "policy boot" "${where}")
  # A code span, emphasis or an inline link must not split a forbidden phrase.
  string(REGEX REPLACE "\\]\\([^)]*\\)" "" flat "${flat}")
  foreach(mark "`" "*" "_")
    string(REPLACE "${mark}" "" flat "${flat}")
  endforeach()
  string(REPLACE "[" "" flat "${flat}")
  foreach(claim "from reset" "reset vector")
    forbid_term("${flat}" "${claim}" "${where}")
  endforeach()
endfunction()

set(JW_PROFILE6_HEADING "Profile 6 policy boot")

# The profile-6 size stated in prose comes from the source constant the profile
# query returns (tests/test_machine.c asserts the two are equal). Reading the
# source keeps this check runnable before anything is built.
function(read_profile6_mib root out)
  read_doc("${root}" src/cartridge_handoff.h header)
  if(NOT header MATCHES "#define[ \t]+JW_CARTRIDGE_MAX_BYTES[ \t]+UINT32_C\\((0x[0-9A-Fa-f]+)\\)")
    message(FATAL_ERROR "JW_DOCS: JW_CARTRIDGE_MAX_BYTES definition not found")
  endif()
  math(EXPR bytes "${CMAKE_MATCH_1}")
  math(EXPR mib "${bytes} / 1048576")
  math(EXPR remainder "${bytes} % 1048576")
  if(mib EQUAL 0 OR NOT remainder EQUAL 0)
    message(FATAL_ERROR "JW_DOCS: JW_CARTRIDGE_MAX_BYTES ${bytes} is not a whole number of MiB")
  endif()
  set(${out} "${mib}" PARENT_SCOPE)
endfunction()

# Every size figure in text that states the profile-6 content size must be that
# size, in MiB, and there must be at least one.
function(require_size_figures text mib where)
  collapse_whitespace("${text}" flat)
  string(REGEX MATCHALL "[0-9][0-9.,]*[ -]?[KMG]i?B" figures "${flat}")
  if(figures STREQUAL "")
    message(FATAL_ERROR "JW_DOCS: ${where} states no size figure")
  endif()
  foreach(figure IN LISTS figures)
    if(NOT figure STREQUAL "${mib} MiB")
      message(FATAL_ERROR "JW_DOCS: ${where} states '${figure}', expected '${mib} MiB'")
    endif()
  endforeach()
endfunction()

# The public profile-6 claims. The probe report is class-only: it states the
# inconclusive result, carries no digit and is linked from the contract. The two
# profile-6 sections carry the queried size, and they and the README paragraph
# carry the policy-boot wording. Drift of the forbidden phrases outside these
# four places is the accepted limit.
function(check_profile6_claims root)
  set(report_name docs/policy-boot-probe.md)
  read_doc("${root}" "${report_name}" report)
  foreach(private .planning /Users/ .local/ "Application Support")
    forbid_term("${report}" "${private}" "${report_name}")
  endforeach()
  require_policy_boot_wording("${report}" "${report_name}")
  string(TOLOWER "${report}" report_lower)
  collapse_whitespace("${report_lower}" report_flat)
  # A bare noun survives inversion, so each negative claim is required whole.
  foreach(sentence "insufficient evidence" "no guest blocker is confirmed" "prediction remains untested")
    require_term("${report_flat}" "${sentence}" "${report_name}")
  endforeach()
  if(report MATCHES "[0-9]")
    message(FATAL_ERROR "JW_DOCS: ${report_name} contains a digit")
  endif()
  read_doc("${root}" docs/policy-boot.md contract)
  require_term("${contract}" "policy-boot-probe.md" docs/policy-boot.md)

  read_profile6_mib("${root}" mib)
  foreach(name docs/supported.md docs/native-contract.md)
    read_doc("${root}" "${name}" page)
    section_of("${page}" "${JW_PROFILE6_HEADING}" "${name}" body)
    set(where "${name} section '${JW_PROFILE6_HEADING}'")
    string(STRIP "${body}" stripped)
    if(stripped STREQUAL "")
      message(FATAL_ERROR "JW_DOCS: ${where}: section is empty")
    endif()
    require_policy_boot_wording("${body}" "${where}")
    string(TOLOWER "${body}" lower)
    collapse_whitespace("${lower}" flat)
    require_term("${flat}" "raw cartridge image of up to ${mib} mib" "${where}")
    require_size_figures("${body}" "${mib}" "${where}")
    require_term("${flat}" "decodes the set that profile 4 accepts" "${where}")
    if(name STREQUAL "docs/supported.md")
      require_term("${flat}" "first guest blocker is unknown" "${where}")
    else()
      foreach(sentence "does not claim retail boot" "or any title, playable or compatibility result"
          "insufficient evidence")
        require_term("${flat}" "${sentence}" "${where}")
      endforeach()
    endif()
  endforeach()

  # The same size restated outside the two profile-6 sections.
  foreach(entry "docs/native-contract.md|Profile and storage" "docs/direct-load.md|Refusal precedence")
    string(REPLACE "|" ";" parts "${entry}")
    list(GET parts 0 name)
    list(GET parts 1 heading)
    read_doc("${root}" "${name}" page)
    section_of("${page}" "${heading}" "${name}" body)
    require_size_figures("${body}" "${mib}" "${name} section '${heading}'")
  endforeach()

  # The blank-line-delimited README paragraph that links the support section.
  read_doc("${root}" README.md readme)
  string(FIND "${readme}" "profile-6-policy-boot" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "JW_DOCS: README.md has no profile-6 paragraph")
  endif()
  string(SUBSTRING "${readme}" 0 ${at} before)
  string(FIND "${before}" "\n\n" start REVERSE)
  if(start EQUAL -1)
    set(start 0)
  else()
    math(EXPR start "${start} + 2")
  endif()
  string(SUBSTRING "${readme}" ${start} -1 paragraph)
  string(FIND "${paragraph}" "\n\n" end)
  if(NOT end EQUAL -1)
    string(SUBSTRING "${paragraph}" 0 ${end} paragraph)
  endif()
  require_policy_boot_wording("${paragraph}" "README.md profile-6 paragraph")
  collapse_whitespace("${paragraph}" paragraph_flat)
  require_term("${paragraph_flat}" "claims no running title" "README.md profile-6 paragraph")
endfunction()

function(run_checks root)
  check_support_page("${root}")
  check_allowlists("${root}")
  check_guide("${root}")
  check_policy_boot("${root}")
  check_profile6_claims("${root}")
endfunction()

if(JW_MODE STREQUAL "check")
  run_checks("${JW_DOC_ROOT}")
  return()
endif()

run_checks("${JW_SOURCE_DIR}")

set(control_count 0)
# Replace one string in a scratch file, which must change it.
function(plant root name file find replace)
  file(READ "${root}/${file}" before)
  string(REPLACE "${find}" "${replace}" after "${before}")
  if(after STREQUAL before)
    message(FATAL_ERROR "JW_DOCS: control ${name} did not change ${file}")
  endif()
  file(WRITE "${root}/${file}" "${after}")
endfunction()

# Copy the checked files into a scratch root, change one string (or two, with a
# second file, find and replace), and require the checks to fail with a JW_DOCS:
# marker that contains the expected text.
function(control name file find replace expected)
  set(root "${JW_TEST_DIR}/support-docs/${name}")
  file(REMOVE_RECURSE "${root}")
  file(MAKE_DIRECTORY "${root}")
  file(COPY "${JW_SOURCE_DIR}/README.md" DESTINATION "${root}")
  file(COPY "${JW_SOURCE_DIR}/docs" DESTINATION "${root}")
  file(COPY "${JW_SOURCE_DIR}/cmake/PrepareLocalArtifact.cmake"
            "${JW_SOURCE_DIR}/cmake/PrepareGameplayArtifact.cmake" DESTINATION "${root}/cmake")
  file(COPY "${JW_SOURCE_DIR}/tools/rebuild-compiled-guest.sh" DESTINATION "${root}/tools")
  file(COPY "${JW_SOURCE_DIR}/fixtures/development/exceptions.cmake" DESTINATION "${root}/fixtures/development")
  file(COPY "${JW_SOURCE_DIR}/include/jaggywar/jaggywar.h" DESTINATION "${root}/include/jaggywar")
  file(COPY "${JW_SOURCE_DIR}/src/cartridge_handoff.h" DESTINATION "${root}/src")
  plant("${root}" "${name}" "${file}" "${find}" "${replace}")
  if(ARGC GREATER 5)
    plant("${root}" "${name}" "${ARGV5}" "${ARGV6}" "${ARGV7}")
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" -DJW_SOURCE_DIR=${JW_SOURCE_DIR}
      -DJW_MODE=check -DJW_DOC_ROOT=${root} -P "${CMAKE_CURRENT_LIST_FILE}"
    RESULT_VARIABLE result OUTPUT_QUIET ERROR_VARIABLE errors)
  if(NOT result STREQUAL "1")
    message(FATAL_ERROR "JW_DOCS: control ${name} exited ${result}, expected 1: ${errors}")
  endif()
  # CMake wraps long messages; compare with the whitespace collapsed.
  string(REGEX REPLACE "[ \n\t]+" " " errors "${errors}")
  string(FIND "${errors}" "JW_DOCS:" marker)
  string(FIND "${errors}" "${expected}" reason)
  if(marker EQUAL -1 OR reason EQUAL -1)
    message(FATAL_ERROR "JW_DOCS: control ${name} failed without '${expected}': ${errors}")
  endif()
  math(EXPR count "${control_count} + 1")
  set(control_count ${count} PARENT_SCOPE)
endfunction()

control(no-video-heading docs/supported.md "## Video standard" "## Video" "no section '## Video standard'")
control(no-boundary-split docs/supported.md "**Not supported:** analog" "Also analog" "section 'Controls' needs")
control(boundary-moved docs/supported.md "retail boot (profiles" "a boot (profiles" "does not contain 'retail boot'")
control(no-readme-link README.md "docs/supported.md" "docs/other.md" "README.md does not contain 'docs/supported.md'")
control(private-locator docs/supported.md "# What Jaggywar supports" "# What Jaggywar supports .planning" "contains '.planning'")
control(no-local-allowlist cmake/PrepareLocalArtifact.cmake "reproducible-evidence|supported)" "reproducible-evidence)" "supported is not in the installed-file allowlist")
control(no-gameplay-member cmake/PrepareGameplayArtifact.cmake "reproducible-evidence supported)" "reproducible-evidence)" "supported is not in the core member list")
control(no-intro-exception docs/development-guest.md "Runtime Library Exception" "Exception" "intro does not contain 'Runtime Library Exception'")
control(script-flag-drift tools/rebuild-compiled-guest.sh "-ffreestanding" "-ffreestanding -fwrapv" "does not contain '-fwrapv'")
control(exceptions-hash-drift fixtures/development/exceptions.cmake "197c2ceabe5a0ac2d65369b386b74ef143ee02b1abec24ba1abaea4236358243" "0000000000000000000000000000000000000000000000000000000000000000" "does not contain '0000000000")

# The policy-boot contract: one mutation per criterion, each changing exactly one
# value, label, vocabulary definition, row, cell, decision, prediction or pointer.
control(policy-entry-ssp docs/policy-boot.md "\$1FFFFC" "\$4000" "does not contain '\$1FFFFC'")
control(policy-entry-sr docs/policy-boot.md "\$2700" "\$2000" "does not contain '\$2700'")
control(policy-label-ssp docs/policy-boot.md "Atari development-system recommendation" "third-party retail report" "does not contain 'Atari development-system recommendation'")
control(policy-label-sr docs/policy-boot.md "68000 documented reset SR" "third-party handover" "does not contain '68000 documented reset SR'")
control(policy-entry-pc docs/policy-boot.md "\$802000" "\$802001" "does not contain '\$802000'")
control(policy-class-decision docs/policy-boot.md "Stop. Record the register family" "Note. Record the register family" "expected 10")
control(policy-class-missing docs/policy-boot.md "Missing-device wait" "Missing device wait" "does not contain 'Missing-device wait'")
control(policy-prediction docs/policy-boot.md "Runner-up:" "Runner up:" "does not contain 'Runner-up:'")
control(policy-pointer docs/supported.md "policy-boot.md" "policy.md" "does not contain 'policy-boot.md'")
control(policy-private-locator docs/policy-boot.md "# Policy boot" "# Policy boot .planning" "contains '.planning'")
control(policy-budget docs/policy-boot.md "4,000,000" "3,000,000" "does not contain '4,000,000'")
control(policy-rights docs/policy-boot.md "tools/public-tree-allowlist.txt" "the allowlist file" "does not contain 'tools/public-tree-allowlist.txt'")
control(policy-reset-source docs/policy-boot.md "\$000004" "\$000008" "does not contain '\$000004'")
control(policy-reset-source-documented docs/policy-boot.md "(Documented;" "(Manual;" "section 'The reset source' does not contain 'Documented'")
control(policy-reset-source-policy docs/policy-boot.md "adopted here as Policy" "adopted here" "section 'The reset source' does not contain 'Policy'")
control(policy-h1 docs/policy-boot.md "# Policy boot (profile 6)" "# Policy boot" "does not contain '# Policy boot (profile 6)'")
control(policy-vocab-documented docs/policy-boot.md "a primary manual" "a manual" "does not contain 'a primary manual'")
control(policy-vocab-policy docs/policy-boot.md "a stated emulator choice" "a choice" "does not contain 'a stated emulator choice'")
control(policy-vocab-third-party docs/policy-boot.md "cited but not authoritative" "cited" "does not contain 'cited but not authoritative'")
control(policy-vocab-conventional docs/policy-boot.md "widely reported with no primary source" "widely reported" "does not contain 'widely reported with no primary source'")
control(policy-vocab-existing-reset docs/policy-boot.md "an observation about the model" "an observation" "does not contain 'an observation about the model'")
control(policy-vocab-existing-stated docs/policy-boot.md "than newly specified" "than specified" "does not contain 'named here rather than newly specified'")
control(policy-vocab-structural docs/policy-boot.md "absent by construction" "absent" "does not contain 'absent by construction'")
control(policy-entry-label docs/policy-boot.md "Existing behaviour, stated" "Existing" "does not contain 'Existing behaviour, stated'")
control(policy-entry-row-label docs/policy-boot.md "| RAM | cleared | Existing reset behaviour |" "| RAM | cleared | Policy |" "row 'RAM' does not contain 'Existing reset behaviour'")
control(policy-entry-alt docs/policy-boot.md "boot-ROM residue" "residue" "does not contain 'boot-ROM residue'")
control(policy-entry-row docs/policy-boot.md "| handoff |" "| removed |" "has no row")
control(policy-class-evidence docs/policy-boot.md "| Stop. Record the register family" "| | Stop. Record the register family" "must have 5 non-empty cells")
# The divergence table is per-row: deleting one difference is refused.
control(policy-divergence-row docs/policy-boot.md "| Boot ROM | executed from its reset vectors | not executed |
" "" "has no row")
# Closure fails by addition too: an eleventh class row is refused.
control(policy-class-eleven docs/policy-boot.md "| 10 | Insufficient evidence (default)" "| 11 | Extra class | reachable when a row is added | an extra row | Stop. Record it. |
| 10 | Insufficient evidence (default)" "expected 10")
# A row that words its decision differently is still a row: the row count refuses it.
control(policy-class-row docs/policy-boot.md "| 10 | Insufficient evidence (default)" "| 11 | Extra class | reachable when a row is added | an extra row | Record it. |
| 10 | Insufficient evidence (default)" "expected 10")

# The probe report: its label, its digit ban, the reset phrasing written with
# capitals across a line break, and the link that reaches it.
control(probe-label docs/policy-boot-probe.md "olicy boot" "olicy startup" "docs/policy-boot-probe.md does not contain 'policy boot'")
control(probe-digit docs/policy-boot-probe.md "# Policy boot probe" "# Policy boot probe 1" "docs/policy-boot-probe.md contains a digit")
control(probe-reset-claim docs/policy-boot-probe.md "# Policy boot probe" "# Policy boot probe\n\nIt ran From\nReset." "docs/policy-boot-probe.md contains 'from reset'")
control(probe-unlinked docs/policy-boot.md "(policy-boot-probe.md)" "(probe.md)" "docs/policy-boot.md does not contain 'policy-boot-probe.md'")

# Profile-6 claims: each forbidden phrasing, capitals, a line wrap, a lost term,
# a renamed or emptied section and a drifted size figure.
read_profile6_mib("${JW_SOURCE_DIR}" mib)
math(EXPR wrong_mib "${mib} + 1")
set(p6 "## ${JW_PROFILE6_HEADING}\n\n")
set(p6_supported "docs/supported.md section '${JW_PROFILE6_HEADING}'")
set(p6_contract "docs/native-contract.md section '${JW_PROFILE6_HEADING}'")
control(p6-supported-claim docs/supported.md "${p6}" "${p6}It starts from reset.\n\n" "${p6_supported} contains 'from reset'")
control(p6-contract-claim docs/native-contract.md "${p6}" "${p6}It reads the reset vector.\n\n" "${p6_contract} contains 'reset vector'")
control(p6-capitals docs/native-contract.md "${p6}" "${p6}It runs FROM RESET.\n\n" "${p6_contract} contains 'from reset'")
control(p6-line-wrap docs/supported.md "${p6}" "${p6}It reads the Reset\nVector.\n\n" "${p6_supported} contains 'reset vector'")
control(p6-readme-label README.md "olicy boot" "olicy startup" "README.md profile-6 paragraph does not contain 'policy boot'")
control(p6-renamed docs/native-contract.md "## ${JW_PROFILE6_HEADING}" "## Profile 6 entry" "docs/native-contract.md has no section '## ${JW_PROFILE6_HEADING}'")
control(p6-emptied docs/native-contract.md "${p6}" "${p6}## Moved\n\n" "${p6_contract}: section is empty")
control(p6-size docs/supported.md "raw cartridge image of up to ${mib} MiB" "raw cartridge image of up to ${wrong_mib} MiB" "${p6_supported} does not contain 'raw cartridge image of up to ${mib} mib'")

# The profile-6 support boundary: the split, each excluded capability and each
# negative claim, inverted or deleted.
control(p6-supported-split docs/supported.md "**Not supported:** retail boot, firmware, the console's" "Also retail boot, firmware, the console's" "section '${JW_PROFILE6_HEADING}' needs")
control(p6-in-image docs/supported.md "raw cartridge image of up to" "cartridge file of up to" "${p6_supported}, supported part does not contain 'raw cartridge image'")
set(p6_out "${p6_supported}, not-supported part does not contain")
control(p6-out-retail-boot docs/supported.md "retail boot, firmware, the console's" "retail start, firmware, the console's" "${p6_out} 'retail boot'")
control(p6-out-firmware docs/supported.md "retail boot, firmware, the console's" "retail boot, the console's" "${p6_out} 'firmware'")
control(p6-out-video docs/supported.md "object-list video, persistent" "video, persistent" "${p6_out} 'object-list video'")
control(p6-out-media docs/supported.md "persistent media, snapshots, JGD1" "snapshots, JGD1" "${p6_out} 'persistent media'")
control(p6-out-snapshots docs/supported.md "snapshots, JGD1, JWH" "JGD1, JWH" "${p6_out} 'snapshots'")
control(p6-out-libretro docs/supported.md "the libretro core, and any title" "the other core, and any title" "${p6_out} 'libretro'")
control(p6-out-title docs/supported.md "any title, playable or compatibility" "any title" "${p6_out} 'title, playable or compatibility'")
control(p6-out-result docs/supported.md "ended as insufficient evidence, and the first guest" "succeeded, and the first guest" "${p6_out} 'insufficient evidence'")
control(p6-supported-blocker docs/supported.md "blocker is unknown" "blocker is known" "${p6_supported} does not contain 'first guest blocker is unknown'")
control(p6-contract-retail docs/native-contract.md "does not claim retail boot" "claims retail boot" "${p6_contract} does not contain 'does not claim retail boot'")
control(p6-contract-title docs/native-contract.md "or any title, playable or compatibility result" "and a title compatibility result" "${p6_contract} does not contain 'or any title, playable or compatibility result'")
control(p6-contract-result docs/native-contract.md "ended as insufficient evidence" "ended as a success" "${p6_contract} does not contain 'insufficient evidence'")
control(p6-readme-title README.md "claims no running title" "runs retail titles" "README.md profile-6 paragraph does not contain 'claims no running title'")
control(probe-blocker docs/policy-boot-probe.md "No guest blocker is confirmed" "The guest blocker is confirmed" "does not contain 'no guest blocker is confirmed'")
control(probe-prediction docs/policy-boot-probe.md "the prediction remains untested" "the prediction was correct" "does not contain 'prediction remains untested'")
control(policy-prediction-result docs/policy-boot.md "so the prediction is untested" "so the prediction was correct" "does not contain 'prediction is untested'")
control(policy-replay docs/policy-boot.md "outside the budget" "inside the budget" "does not contain 'second replay is outside the budget'")
control(p6-code-span docs/supported.md "${p6}" "${p6}It boots from `reset`.\n\n" "${p6_supported} contains 'from reset'")
control(p6-emphasis docs/supported.md "${p6}" "${p6}It reads the **reset** vector.\n\n" "${p6_supported} contains 'reset vector'")
control(p6-underscore docs/supported.md "${p6}" "${p6}It boots from _reset_.\n\n" "${p6_supported} contains 'from reset'")
control(p6-link docs/supported.md "${p6}" "${p6}It boots from [reset](x.md).\n\n" "${p6_supported} contains 'from reset'")
control(p6-link-text docs/supported.md "${p6}" "${p6}It reads the [reset](x.md) vector.\n\n" "${p6_supported} contains 'reset vector'")
# The profile-6 label inside each section. The heading holds the phrase too, so
# it is put back after the replacement.
control(p6-supported-label docs/supported.md "olicy boot" "olicy startup" "${p6_supported} does not contain 'policy boot'"
  docs/supported.md "## Profile 6 policy startup" "## ${JW_PROFILE6_HEADING}")
control(p6-contract-label docs/native-contract.md "olicy boot" "olicy startup" "${p6_contract} does not contain 'policy boot'"
  docs/native-contract.md "## Profile 6 policy startup" "## ${JW_PROFILE6_HEADING}")
control(p6-readme-missing README.md "profile-6-policy-boot" "profile-six" "README.md has no profile-6 paragraph")
control(probe-result docs/policy-boot-probe.md "Insufficient evidence" "Conclusive evidence" "does not contain 'insufficient evidence'")
control(probe-private-locator docs/policy-boot-probe.md "# Policy boot probe" "# Policy boot probe .local/" "docs/policy-boot-probe.md contains '.local/'")

# The budget paragraph states limits, not enforcement.
control(budget-enforcement docs/policy-boot.md "not a record of what the run enforced" "all of which the run enforced" "does not contain 'not a record of what the run enforced'")
control(budget-stopped docs/policy-boot.md "It stopped before guest execution" "It ran to the limit" "does not contain 'stopped before guest execution'")

# The size follows the source constant, and every size figure in the section
# follows it too.
math(EXPR wrong_bytes "${wrong_mib} * 1048576" OUTPUT_FORMAT HEXADECIMAL)
control(p6-size-source src/cartridge_handoff.h "JW_CARTRIDGE_MAX_BYTES UINT32_C(0x200000)" "JW_CARTRIDGE_MAX_BYTES UINT32_C(${wrong_bytes})" "${p6_supported} does not contain 'raw cartridge image of up to ${wrong_mib} mib'")
control(p6-supported-figure docs/supported.md "bounded by the admitted length" "bounded by the admitted length and ${wrong_mib} MiB" "${p6_supported} states '${wrong_mib} MiB'")
control(p6-contract-figure docs/native-contract.md "its ${mib} MiB cartridge buffer" "its ${wrong_mib} MiB cartridge buffer" "${p6_contract} states '${wrong_mib} MiB'")
control(p6-contract-unit docs/native-contract.md "its ${mib} MiB cartridge buffer" "its ${mib} MB cartridge buffer" "${p6_contract} states '${mib} MB'")
set(storage "docs/native-contract.md section 'Profile and storage'")
set(precedence "docs/direct-load.md section 'Refusal precedence'")
control(size-storage-allocation docs/native-contract.md "a second ${mib} MiB allocation" "a second ${wrong_mib} MiB allocation" "${storage} states '${wrong_mib} MiB'")
control(size-storage-content docs/native-contract.md "`max_content_bytes` ${mib} MiB, `max_payload_bytes` 0, and" "`max_content_bytes` ${wrong_mib} MiB, `max_payload_bytes` 0, and" "${storage} states '${wrong_mib} MiB'")
control(size-direct-load docs/direct-load.md "Size above ${mib} MiB" "Size above ${wrong_mib} MiB" "${precedence} states '${wrong_mib} MiB'")
control(size-direct-load-gone docs/direct-load.md "Size above ${mib} MiB" "Size above the queried maximum" "${precedence} states no size figure")
control(p6-supported-cpu docs/supported.md "set that profile 4 accepts" "set that profile 2 accepts" "${p6_supported} does not contain 'decodes the set that profile 4 accepts'")
control(p6-contract-cpu docs/native-contract.md "set that profile 4 accepts" "set that profile 2 accepts" "${p6_contract} does not contain 'decodes the set that profile 4 accepts'")

# Budget drift: each keeps the earlier presence checks satisfied, so the exact
# binding is what fails.
control(budget-total docs/policy-boot.md "reached 4,000,000" "reached 3,000,000" "budget figure 'total steps' is 3000000, expected 4000000")
control(budget-minutes docs/policy-boot.md "30-minute box expired |" "45-minute box expired |" "budget figure 'wall-clock minutes' is 45, expected 30")
control(budget-replays docs/policy-boot.md "1 replay and 0 fixes" "1 replay and 0 fixes (or 2 replays)" "budget figure 'replays' is 2, expected 1")
control(budget-fixes docs/policy-boot.md "1 replay and 0 fixes" "1 replay and 0 fixes, then 1 fixes" "budget figure 'fixes' is 1, expected 0")
control(budget-reproducibility docs/policy-boot.md "against one replay" "against two replays" "budget figure 'reproducibility replay count'")
control(budget-per-call docs/policy-boot.md "is 1,000,000" "is 2,000,000, not 1,000,000" "budget figure 'per-call cap' is 2000000, expected 1000000")
control(budget-header include/jaggywar/jaggywar.h "JW_MAX_WORK_STEPS UINT32_C(1000000)" "JW_MAX_WORK_STEPS UINT32_C(2000000)" "budget figure 'per-call cap' is 1000000, expected 2000000")
control(budget-headroom docs/policy-boot.md "loop; four times" "loop; eight times" "budget figure 'headroom multiple'")
# The header and the page agree on a new cap, so only the multiple is wrong.
control(budget-headroom-value include/jaggywar/jaggywar.h "JW_MAX_WORK_STEPS UINT32_C(1000000)" "JW_MAX_WORK_STEPS UINT32_C(2000000)" "budget figure 'headroom multiple'"
  docs/policy-boot.md "is 1,000,000" "is 2,000,000 (was 1,000,000)")
control(budget-header-missing include/jaggywar/jaggywar.h "JW_MAX_WORK_STEPS UINT32_C(" "JW_OTHER_STEPS UINT32_C(" "has no JW_MAX_WORK_STEPS definition")
control(budget-bounded docs/policy-boot.md "bounded at 4,000,000" "bounded at 3,000,000" "budget figure 'total steps' is 3000000, expected 4000000")
control(budget-reaching docs/policy-boot.md "reaching 4,000,000" "reaching 5,000,000" "budget figure 'total steps' is 5000000, expected 4000000")
control(budget-grouped docs/policy-boot.md "## Rights position and enforcement" "## Rights position and enforcement\n\nThe cap is 3,500,000." "budget figure 'other grouped integer' is 3500000")

message(STATUS "JW_DOCS: ${control_count} controls ran")
