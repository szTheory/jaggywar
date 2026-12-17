cmake_minimum_required(VERSION 3.20)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/VerificationRun.cmake")
# This is an allowlist for one deliberately constrained workflow, not a YAML
# parser or proof of a GitHub-hosted run. Unexpected effective lines fail closed.
function(normalize out text)
  string(REPLACE "\r\n" "\n" text "${text}")
  # Brackets and backslashes would otherwise join list elements.
  string(REPLACE "\\" "<BS>" text "${text}")
  string(REPLACE "[" "<LB>" text "${text}")
  string(REPLACE "]" "<RB>" text "${text}")
  string(REPLACE ";" "\\;" text "${text}")
  string(REPLACE "\n" ";" lines "${text}")
  set(result "")
  # Indentation of the key that opened a block scalar (| or >). Its lines are
  # the value, where # is not a YAML comment, so they are kept as written.
  set(block -1)
  foreach(line IN LISTS lines)
    # CMake before 4.1 rejects a pattern that can match nothing.
    string(REGEX REPLACE "^ +" "" unindented "${line}")
    string(LENGTH "${line}" indent)
    string(LENGTH "${unindented}" length)
    math(EXPR indent "${indent} - ${length}")
    if(block GREATER -1 AND (indent GREATER block OR line MATCHES "^ *$"))
      string(APPEND result "${line}\n")
      continue()
    endif()
    set(block -1)
    string(REGEX REPLACE "[ \t]+#.*$" "" line "${line}")
    string(REGEX REPLACE "[ \t]+$" "" line "${line}")
    if(NOT line MATCHES "^[ \t]*(#.*)?$")
      string(APPEND result "${line}\n")
      if(line MATCHES ":[ \t]+[|>][-+0-9]*$")
        set(block ${indent})
      endif()
    endif()
  endforeach()
  set(${out} "${result}" PARENT_SCOPE)
endfunction()
# Every workflow in the repository, each pinned line for line.
function(jw_check_prepared_workflow path name)
  if(NOT EXISTS "${path}" OR IS_SYMLINK "${path}")
    message(FATAL_ERROR "prepared CI policy: workflow required")
  endif()
  file(SIZE "${path}" size)
  if(size GREATER 16384)
    message(FATAL_ERROR "prepared CI policy: workflow exceeds bound")
  endif()
  file(READ "${path}" actual LIMIT 16385)
  set(expected_verify [==[
name: Required portable core guest and gameplay verification
on:
  push:
    branches: [main]
  pull_request:
  workflow_dispatch:
  workflow_call:
    outputs:
      tested:
        value: ${{ jobs.portable.outputs.tested }}
permissions:
  contents: read
concurrency:
  group: verify-${{ github.workflow }}-${{ github.ref == 'refs/heads/main' && (github.event_name == 'push' && github.sha || github.run_id) || github.ref }}
  cancel-in-progress: true
jobs:
  portable:
    runs-on: ubuntu-24.04
    timeout-minutes: 15
    outputs:
      tested: ${{ steps.commit.outputs.sha }}
    steps:
      - name: Checkout
        uses: actions/checkout@1af3b93b6815bc44a9784bd300feb67ff0d1eeb3
        with:
          persist-credentials: false
      - name: Check public tree
        run: sh tools/check-public-tree
      - name: Required portable local verification
        timeout-minutes: 12
        run: cmake -P cmake/Verify.cmake
      - name: Record verified commit
        id: commit
        run: echo "sha=$(git rev-parse HEAD)" >> "$GITHUB_OUTPUT"
      - name: Retain portable verification evidence
        if: ${{ !cancelled() }}
        uses: actions/upload-artifact@ea165f8d65b6e75b540449e92b4886f43607fa02
        with:
          name: portable-verification-evidence
          if-no-files-found: error
          include-hidden-files: false
          retention-days: 7
          path: |
            build/verification-runs/current.json
            build/verification-runs/*/receipt.json
            build/verification-runs/*/*.log
            build/verification-runs/*/debug/*-manifest.txt
            build/verification-runs/*/release/*-manifest.txt
            build/verification-runs/*/debug/report.json
            build/verification-runs/*/release/report.json
            build/verification-runs/*/debug/baseline*.json
            build/verification-runs/*/release/baseline*.json
            build/verification-runs/*/debug/ArtifactCurrent.json
            build/verification-runs/*/release/ArtifactCurrent.json
            build/verification-runs/*/release/gameplay-installed.json
            build/verify-release/gameplay-installed/*/*/controls-*/changed.json
            build/verify-release/gameplay-installed/*/*/controls-*/wrong-outcome.json
            build/verify-release/gameplay-installed/*/*/controls-*/result.json
            build/verify-*/Testing/Temporary/LastTest.log
  required:
    needs: [portable]
    if: ${{ always() }}
    runs-on: ubuntu-24.04
    timeout-minutes: 5
    steps:
      - name: Require every pull-request job
        env:
          PORTABLE: ${{ needs.portable.result }}
        run: test "$PORTABLE" = success
]==])
  set(expected_platform [==[
name: Platform verification
on:
  workflow_call:
    outputs:
      macos:
        value: ${{ jobs.macos.outputs.tested }}
      windows:
        value: ${{ jobs.windows.outputs.tested }}
permissions:
  contents: read
jobs:
  macos:
    runs-on: macos-15
    timeout-minutes: 15
    outputs:
      tested: ${{ steps.commit.outputs.sha }}
    steps:
      - name: Checkout
        uses: actions/checkout@1af3b93b6815bc44a9784bd300feb67ff0d1eeb3
        with:
          persist-credentials: false
      - name: Required portable local verification
        timeout-minutes: 12
        run: cmake -P cmake/Verify.cmake
      - name: Record verified commit
        id: commit
        shell: bash
        run: echo "sha=$(git rev-parse HEAD)" >> "$GITHUB_OUTPUT"
      - name: Retain verification logs
        if: ${{ failure() }}
        uses: actions/upload-artifact@ea165f8d65b6e75b540449e92b4886f43607fa02
        with:
          name: macos-verification-logs
          if-no-files-found: warn
          include-hidden-files: false
          retention-days: 7
          path: |
            build/verification-runs/*/receipt.json
            build/verification-runs/*/*.log
            build/verify-*/Testing/Temporary/LastTest.log
  windows:
    runs-on: windows-2025
    timeout-minutes: 15
    outputs:
      tested: ${{ steps.commit.outputs.sha }}
    steps:
      - name: Checkout
        uses: actions/checkout@1af3b93b6815bc44a9784bd300feb67ff0d1eeb3
        with:
          persist-credentials: false
      - name: Required portable local verification
        timeout-minutes: 12
        run: cmake -P cmake/Verify.cmake
      - name: Record verified commit
        id: commit
        shell: bash
        run: echo "sha=$(git rev-parse HEAD)" >> "$GITHUB_OUTPUT"
      - name: Retain verification logs
        if: ${{ failure() }}
        uses: actions/upload-artifact@ea165f8d65b6e75b540449e92b4886f43607fa02
        with:
          name: windows-verification-logs
          if-no-files-found: warn
          include-hidden-files: false
          retention-days: 7
          path: |
            build/verification-runs/*/receipt.json
            build/verification-runs/*/*.log
            build/verify-*/Testing/Temporary/LastTest.log
]==])
  set(expected_platform-weekly [==[
name: Weekly platform verification
on:
  schedule:
    - cron: '23 7 * * 1'
  workflow_dispatch:
permissions:
  contents: read
concurrency:
  group: platform-weekly-${{ github.ref }}
  cancel-in-progress: false
jobs:
  due:
    runs-on: ubuntu-24.04
    timeout-minutes: 5
    permissions:
      actions: read
    outputs:
      run: ${{ steps.due.outputs.run }}
    steps:
      - name: Compare with the latest completed run
        id: due
        env:
          GH_TOKEN: ${{ github.token }}
          EVENT: ${{ github.event_name }}
        run: |
          # An unreadable history runs the platforms.
          last=$(gh api "repos/$GITHUB_REPOSITORY/actions/workflows/platform-weekly.yml/runs?branch=main&status=completed&per_page=1" --jq '"\(.workflow_runs[0].head_sha) \(.workflow_runs[0].conclusion)"') || last=
          run=true
          if [ "$EVENT" = schedule ] && [ "$last" = "$GITHUB_SHA success" ]; then run=false; fi
          echo "head=$GITHUB_SHA latest_completed=${last:-none} run=$run"
          echo "run=$run" >> "$GITHUB_OUTPUT"
  platforms:
    needs: [due]
    if: ${{ needs.due.outputs.run == 'true' }}
    uses: ./.github/workflows/platform.yml
]==])
  set(expected_release-gate [==[
name: Release gate
on:
  workflow_call:
    outputs:
      sha:
        value: ${{ jobs.gate.outputs.sha }}
  workflow_dispatch:
permissions:
  contents: read
jobs:
  linux:
    uses: ./.github/workflows/verify.yml
  platforms:
    uses: ./.github/workflows/platform.yml
  gate:
    needs: [linux, platforms]
    if: ${{ always() }}
    runs-on: ubuntu-24.04
    timeout-minutes: 5
    outputs:
      sha: ${{ steps.verified.outputs.sha }}
    steps:
      - name: Checkout
        uses: actions/checkout@1af3b93b6815bc44a9784bd300feb67ff0d1eeb3
        with:
          persist-credentials: false
      - name: Require all three platforms on this commit
        env:
          LINUX_RESULT: ${{ needs.linux.result }}
          PLATFORMS_RESULT: ${{ needs.platforms.result }}
          LINUX: ${{ needs.linux.outputs.tested }}
          MACOS: ${{ needs.platforms.outputs.macos }}
          WINDOWS: ${{ needs.platforms.outputs.windows }}
        run: >-
          cmake "-DJW_COMMIT=$GITHUB_SHA"
          "-DJW_LINUX_RESULT=$LINUX_RESULT" "-DJW_PLATFORMS_RESULT=$PLATFORMS_RESULT"
          "-DJW_LINUX=$LINUX" "-DJW_MACOS=$MACOS" "-DJW_WINDOWS=$WINDOWS"
          -P cmake/RequirePlatforms.cmake
      - name: Report the verified commit
        id: verified
        run: echo "sha=$GITHUB_SHA" >> "$GITHUB_OUTPUT"
]==])
  if(NOT DEFINED expected_${name})
    message(FATAL_ERROR "prepared CI policy: unreviewed workflow ${name}")
  endif()
  normalize(actual "${actual}")
  normalize(expected "${expected_${name}}")
  if(NOT actual STREQUAL expected)
    message(FATAL_ERROR "prepared CI policy: ${name} differs from reviewed triggers/runners/permissions/pins/timeouts/commands/dependencies allowlist")
  endif()
endfunction()
# The release decision is run, not only read: it must pass for three platforms on
# one commit and fail for each way a platform job can be skipped or missing.
function(jw_check_release_decision script)
  set(commit 0123456789abcdef0123456789abcdef01234567)
  foreach(case none JW_COMMIT= JW_LINUX= JW_MACOS= JW_WINDOWS= JW_WINDOWS=89abcdef
      JW_LINUX_RESULT=failure JW_PLATFORMS_RESULT=skipped JW_PLATFORMS_RESULT=failure
      JW_PLATFORMS_RESULT=cancelled JW_PLATFORMS_RESULT=)
    set(arguments "-DJW_COMMIT=${commit}" -DJW_LINUX_RESULT=success -DJW_PLATFORMS_RESULT=success
      "-DJW_LINUX=${commit}" "-DJW_MACOS=${commit}" "-DJW_WINDOWS=${commit}")
    set(wanted 0)
    if(NOT case STREQUAL "none")
      list(APPEND arguments "-D${case}")
      set(wanted 1)
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" ${arguments} -P "${script}"
      RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 3)
    if(NOT result STREQUAL "${wanted}" OR (wanted AND NOT errors MATCHES "release gate"))
      message(FATAL_ERROR "prepared CI policy: release decision wrong for ${case}: ${result} ${errors}")
    endif()
  endforeach()
endfunction()
# Runs the lane's own code with a recording runner in place of jw_run_stage.
# The fake CTest log of JW_LANE_STAGE carries JW_LANE_FAULT.
if(DEFINED JW_LANE_STAGE)
  include("${CMAKE_CURRENT_LIST_DIR}/../cmake/GameplayEvidence.cmake")
  function(jw_run_stage stage)
    message("lane stage ${stage}")
    set(names "")
    if(stage STREQUAL "handoff-policy")
      set(names jw_prepared_ci jw_support_docs jw_gitattributes)
    elseif(stage STREQUAL "handoff-ctest")
      set(names jw_catch_guest_rebuild jw_libretro_gameplay jw_libretro_cartridge_handoff)
    endif()
    set(log "")
    set(number 0)
    foreach(name IN LISTS names)
      math(EXPR number "${number}+1")
      set(outcome "  Passed")
      if(stage STREQUAL JW_LANE_STAGE AND number EQUAL 3)
        if(JW_LANE_FAULT STREQUAL "missing")
          continue()
        elseif(JW_LANE_FAULT STREQUAL "skipped")
          set(outcome "***Skipped")
        elseif(JW_LANE_FAULT STREQUAL "not-run")
          set(outcome "***Not Run")
        endif()
      endif()
      string(APPEND log "${number}/3 Test #${number}: ${name} ......${outcome}    0.01 sec\n")
    endforeach()
    file(WRITE "${run_dir}/${stage}.stdout.log" "${log}")
    file(WRITE "${run_dir}/${stage}.stderr.log" "")
  endfunction()
  set(verify_libretro ON)
  set(run_dir "${JW_LANE_DIR}")
  set(JW_CTEST ctest)
  include("${JW_LANE_SCRIPT}")
  return()
endif()
# The lane stops the gate at the first test that did not pass, the cheap source
# checks come before the build, and the whole lane before the Debug and Release
# trees.
function(jw_check_lane_runs path work)
  file(READ "${path}" text)
  string(REPLACE "\r\n" "\n" text "${text}")
  string(FIND "${text}" "if(verify_libretro)\n  set(handoff_binary" first)
  string(FIND "${text}" "foreach(config IN LISTS configurations)" loop)
  string(FIND "${text}" "set(configurations " end)
  if(first EQUAL -1 OR NOT end GREATER first OR NOT loop GREATER end)
    message(FATAL_ERROR "prepared CI policy: handoff lane must come before the configuration loop")
  endif()
  math(EXPR length "${end} - ${first}")
  string(SUBSTRING "${text}" ${first} ${length} lane)
  file(WRITE "${work}/lane.cmake" "${lane}")
  set(policy "lane stage handoff-configure;lane stage handoff-policy")
  set(whole "${policy};lane stage handoff-build;lane stage handoff-ctest")
  foreach(case none:none handoff-policy:missing handoff-policy:skipped
      handoff-ctest:missing handoff-ctest:skipped handoff-ctest:not-run)
    string(REPLACE ":" ";" parts "${case}")
    list(GET parts 0 stage)
    list(GET parts 1 fault)
    execute_process(COMMAND "${CMAKE_COMMAND}" "-DJW_LANE_STAGE=${stage}" "-DJW_LANE_FAULT=${fault}"
      "-DJW_LANE_SCRIPT=${work}/lane.cmake" "-DJW_LANE_DIR=${work}" -P "${CMAKE_CURRENT_FUNCTION_LIST_FILE}"
      RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 3)
    string(REGEX MATCHALL "lane stage [a-z-]+" stages "${errors}")
    if(stage STREQUAL "none")
      if(NOT result STREQUAL "0" OR NOT stages STREQUAL whole)
        message(FATAL_ERROR "prepared CI policy: handoff lane did not run its stages in order: ${result} ${errors}")
      endif()
    else()
      set(expected "${whole}")
      if(stage STREQUAL "handoff-policy")
        set(expected "${policy}")
      endif()
      if(NOT result STREQUAL "1" OR NOT errors MATCHES "gameplay (execution|inventory)" OR NOT stages STREQUAL expected)
        message(FATAL_ERROR "prepared CI policy: handoff lane accepted ${fault} in ${stage}: ${result} ${errors}")
      endif()
    endif()
  endforeach()
endfunction()
# Only Linux x86-64 runs the handoff lane, so every host pins its source (the
# guard, its stages, the option and the tests that must have run) and runs it
# against a fake runner.
function(jw_check_handoff_lane path work)
  file(READ "${path}" actual)
  normalize(actual "${actual}")
  foreach(required
      [==[
if(verify_libretro)
  set(handoff_binary ]==]
      [==[jw_run_stage(handoff-configure ]==]
      [==[
  include("${binary}/VerificationScope.cmake")
  jw_require_file_route("${JW_HOST_FILE_ROUTE_AVAILABLE}" "${CMAKE_HOST_WIN32}")
]==]
      [==[-DJW_LIBRETRO_CARTRIDGE_HANDOFF=ON]==]
      [==[jw_run_stage(handoff-build ]==]
      [==[
  jw_verify_handoff_tests(handoff-ctest "jw_libretro_gameplay|jw_libretro_cartridge_handoff"
    jw_catch_guest_rebuild jw_libretro_gameplay jw_libretro_cartridge_handoff)
]==])
    string(FIND "${actual}" "${required}" offset)
    if(offset EQUAL -1)
      message(FATAL_ERROR "prepared CI policy: handoff lane differs, missing: ${required}")
    endif()
  endforeach()
  jw_check_lane_runs("${path}" "${work}")
endfunction()
if(JW_CI_CHECK_ONLY)
  if(DEFINED JW_VERIFY_SCRIPT)
    jw_check_handoff_lane("${JW_VERIFY_SCRIPT}" "${JW_VERIFY_SCRIPT}.lane")
  else()
    jw_check_prepared_workflow("${JW_WORKFLOW}" "${JW_WORKFLOW_NAME}")
  endif()
  return()
endif()
set(workflows "${CMAKE_CURRENT_LIST_DIR}/../.github/workflows")
file(GLOB names RELATIVE "${workflows}" "${workflows}/*")
list(SORT names)
if(NOT names STREQUAL "platform-weekly.yml;platform.yml;release-gate.yml;verify.yml")
  message(FATAL_ERROR "prepared CI policy: workflow inventory differs: ${names}")
endif()
foreach(name verify platform platform-weekly release-gate)
  jw_check_prepared_workflow("${workflows}/${name}.yml" "${name}")
endforeach()
jw_check_release_decision("${CMAKE_CURRENT_LIST_DIR}/../cmake/RequirePlatforms.cmake")
file(READ "${workflows}/verify.yml" original)
jw_guard_receipt_path("${JW_CI_TEST_DIR}")
if(EXISTS "${JW_CI_TEST_DIR}" OR IS_SYMLINK "${JW_CI_TEST_DIR}")
  message(FATAL_ERROR "Prepared CI controls require a fresh directory")
endif()
file(MAKE_DIRECTORY "${JW_CI_TEST_DIR}")
# Arguments are flag:windows-host:expected-exit.
file(WRITE "${JW_CI_TEST_DIR}/file-route.cmake"
  "include(\"${CMAKE_CURRENT_LIST_DIR}/../cmake/VerificationRun.cmake\")\njw_require_file_route(\"\${FLAG}\" \"\${WINDOWS}\")\n")
foreach(case ON::0 ON:1:0 OFF:1:0 OFF::1 OFF:0:1 ::1)
  string(REPLACE ":" ";" parts "${case}:")
  list(GET parts 0 flag)
  list(GET parts 1 windows)
  list(GET parts 2 wanted)
  execute_process(COMMAND "${CMAKE_COMMAND}" "-DFLAG=${flag}" "-DWINDOWS=${windows}" -P "${JW_CI_TEST_DIR}/file-route.cmake"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 3)
  if(NOT result STREQUAL "${wanted}" OR (wanted AND NOT errors MATCHES "file route unavailable"))
    message(FATAL_ERROR "prepared CI policy: file route requirement wrong for ${case}: ${result} ${errors}")
  endif()
endforeach()
foreach(kind command public-tree permissions timeout retention missing-files condition broad-upload ignore-failure pin extra-job
    aggregator-conditional aggregator-accepts-skip aggregator-no-needs not-callable
    push-all-branches no-pull-request pull-request-target no-concurrency no-cancel main-shared-group dispatch-shares-push)
  set(changed "${original}")
  if(kind STREQUAL command)
    string(REPLACE "cmake -P cmake/Verify.cmake" "cmake -E true" changed "${changed}")
  elseif(kind STREQUAL public-tree)
    string(REPLACE "sh tools/check-public-tree" "cmake -E true" changed "${changed}")
  elseif(kind STREQUAL permissions)
    string(REPLACE "contents: read" "contents: write" changed "${changed}")
  elseif(kind STREQUAL timeout)
    string(REPLACE "timeout-minutes: 15" "timeout-minutes: 360" changed "${changed}")
  elseif(kind STREQUAL retention)
    string(REPLACE "retention-days: 7" "retention-days: 90" changed "${changed}")
  elseif(kind STREQUAL missing-files)
    string(REPLACE "if-no-files-found: error" "if-no-files-found: ignore" changed "${changed}")
  elseif(kind STREQUAL condition)
    string(REPLACE "!cancelled()" "success()" changed "${changed}")
  elseif(kind STREQUAL broad-upload)
    string(REPLACE "build/verification-runs/*/*.log" "build/**" changed "${changed}")
  elseif(kind STREQUAL ignore-failure)
    string(REPLACE "run: cmake -P" "continue-on-error: true\n        run: cmake -P" changed "${changed}")
  elseif(kind STREQUAL pin)
    string(REPLACE "checkout@1af3b93b6815bc44a9784bd300feb67ff0d1eeb3" "checkout@v6" changed "${changed}")
  elseif(kind STREQUAL aggregator-conditional)
    string(REPLACE "if: \${{ always() }}" "if: \${{ success() }}" changed "${changed}")
  elseif(kind STREQUAL aggregator-accepts-skip)
    string(REPLACE "test \"$PORTABLE\" = success" "test \"$PORTABLE\" != failure" changed "${changed}")
  elseif(kind STREQUAL aggregator-no-needs)
    string(REPLACE "    needs: [portable]\n" "" changed "${changed}")
  elseif(kind STREQUAL not-callable)
    string(REPLACE "  workflow_call:\n" "" changed "${changed}")
  elseif(kind STREQUAL push-all-branches)
    string(REPLACE "branches: [main]" "branches: ['**']" changed "${changed}")
  elseif(kind STREQUAL no-pull-request)
    string(REPLACE "  pull_request:\n" "" changed "${changed}")
  elseif(kind STREQUAL pull-request-target)
    string(REPLACE "  pull_request:\n" "  pull_request_target:\n" changed "${changed}")
  elseif(kind STREQUAL no-concurrency)
    string(REPLACE "concurrency:" "concurrency-disabled:" changed "${changed}")
  elseif(kind STREQUAL no-cancel)
    string(REPLACE "cancel-in-progress: true" "cancel-in-progress: false" changed "${changed}")
  elseif(kind STREQUAL main-shared-group)
    string(REPLACE "github.ref == 'refs/heads/main' && (github.event_name == 'push' && github.sha || github.run_id) || " "" changed "${changed}")
  elseif(kind STREQUAL dispatch-shares-push)
    string(REPLACE "github.run_id" "github.sha" changed "${changed}")
  else()
    string(APPEND changed "  extra:\n    runs-on: ubuntu-latest\n    steps: []\n")
  endif()
  if(changed STREQUAL original)
    message(FATAL_ERROR "prepared CI policy: mutation did not change ${kind}")
  endif()
  set(path "${JW_CI_TEST_DIR}/${kind}.yml")
  jw_write_receipt("${path}" "${changed}")
  execute_process(COMMAND "${CMAKE_COMMAND}" -DJW_CI_CHECK_ONLY=ON "-DJW_WORKFLOW=${path}" -DJW_WORKFLOW_NAME=verify -P "${CMAKE_CURRENT_LIST_FILE}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 3)
  jw_write_receipt("${JW_CI_TEST_DIR}/${kind}.log" "result=${result}\n${output}${errors}")
  if(NOT result STREQUAL "1" OR NOT errors MATCHES "prepared CI policy")
    message(FATAL_ERROR "prepared CI policy: weakened workflow accepted: ${kind}")
  endif()
endforeach()
# Each row is workflow|control|reviewed text|weakened text.
foreach(row
    "platform|no-windows|  windows:\n|  windows-disabled:\n"
    "platform|no-macos|runs-on: macos-15|runs-on: ubuntu-24.04"
    "platform|command|run: cmake -P cmake/Verify.cmake|run: cmake -E true"
    "platform|write-permission|contents: read|contents: write"
    "platform|pin|checkout@1af3b93b6815bc44a9784bd300feb67ff0d1eeb3|checkout@v6"
    "platform|timeout|timeout-minutes: 15|timeout-minutes: 360"
    "platform|on-pull-request|  workflow_call:\n|  pull_request:\n  workflow_call:\n"
    "platform|ignore-failure|run: cmake -P|continue-on-error: true\n        run: cmake -P"
    "platform-weekly|on-pull-request|  workflow_dispatch:\n|  workflow_dispatch:\n  pull_request:\n"
    "release-gate|on-pull-request|  workflow_dispatch:\n|  workflow_dispatch:\n  pull_request:\n"
    "platform-weekly|no-schedule|    - cron: '23 7 * * 1'|    - cron: '0 0 31 2 *'"
    "platform-weekly|no-dispatch|  workflow_dispatch:\n|"
    "platform-weekly|manual-skippable|[ \"$EVENT\" = schedule ] && |"
    "platform-weekly|older-success-counts|status=completed|status=success"
    "platform-weekly|failed-run-counts|\"$GITHUB_SHA success\"|\"$GITHUB_SHA failure\""
    "platform-weekly|unknown-history-skips|run=true\n          if|run=false\n          if"
    "platform-weekly|broad-permission|actions: read|actions: write"
    "release-gate|no-linux|uses: ./.github/workflows/verify.yml|uses: ./.github/workflows/platform.yml"
    "release-gate|no-needs|needs: [linux, platforms]|needs: [linux]"
    "release-gate|conditional|if: \${{ always() }}|if: \${{ success() }}"
    "release-gate|conditional-platforms|  platforms:\n    uses|  platforms:\n    if: \${{ false }}\n    uses"
    "release-gate|reused-proof|needs.platforms.outputs.windows|github.sha"
    "release-gate|not-callable|  workflow_call:\n|"
    "release-gate|publishes|contents: read|contents: write"
    "release-gate|no-sha-output|value: \${{ jobs.gate.outputs.sha }}|value: main"
    "release-gate|commented-command|run: >-\n|run: >-\n          #\n"
    "release-gate|commented-argument|\"-DJW_COMMIT=$GITHUB_SHA\"|\"-DJW_COMMIT=$GITHUB_SHA\" #")
  string(REPLACE "|" ";" parts "${row}|")
  list(GET parts 0 name)
  list(GET parts 1 kind)
  list(GET parts 2 reviewed)
  list(GET parts 3 weakened)
  string(REPLACE "\\n" "\n" reviewed "${reviewed}")
  string(REPLACE "\\n" "\n" weakened "${weakened}")
  file(READ "${workflows}/${name}.yml" original)
  string(REPLACE "${reviewed}" "${weakened}" changed "${original}")
  if(changed STREQUAL original)
    message(FATAL_ERROR "prepared CI policy: mutation did not change ${name} ${kind}")
  endif()
  set(path "${JW_CI_TEST_DIR}/${name}-${kind}.yml")
  jw_write_receipt("${path}" "${changed}")
  execute_process(COMMAND "${CMAKE_COMMAND}" -DJW_CI_CHECK_ONLY=ON "-DJW_WORKFLOW=${path}" "-DJW_WORKFLOW_NAME=${name}" -P "${CMAKE_CURRENT_LIST_FILE}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 3)
  jw_write_receipt("${JW_CI_TEST_DIR}/${name}-${kind}.log" "result=${result}\n${output}${errors}")
  if(NOT result STREQUAL "1" OR NOT errors MATCHES "prepared CI policy")
    message(FATAL_ERROR "prepared CI policy: weakened workflow accepted: ${name} ${kind}")
  endif()
endforeach()
set(verify "${CMAKE_CURRENT_LIST_DIR}/../cmake/Verify.cmake")
jw_check_handoff_lane("${verify}" "${JW_CI_TEST_DIR}/lane")
file(READ "${verify}" original)
foreach(kind lane-disabled no-configure option-off no-build test-dropped
    names-unchecked policy-dropped policy-after-build lane-after-loop file-route-unchecked)
  set(changed "${original}")
  if(kind STREQUAL file-route-unchecked)
    string(REPLACE "  jw_require_file_route(" "  message(STATUS " changed "${changed}")
  elseif(kind STREQUAL lane-disabled)
    string(REPLACE "if(verify_libretro)\n  set(handoff_binary" "if(FALSE)\n  set(handoff_binary" changed "${changed}")
  elseif(kind STREQUAL no-configure)
    string(REPLACE "jw_run_stage(handoff-configure" "message(STATUS" changed "${changed}")
  elseif(kind STREQUAL option-off)
    string(REPLACE "-DJW_LIBRETRO_CARTRIDGE_HANDOFF=ON" "" changed "${changed}")
  elseif(kind STREQUAL no-build)
    string(REPLACE "jw_run_stage(handoff-build" "message(STATUS" changed "${changed}")
  elseif(kind STREQUAL test-dropped)
    string(REPLACE " jw_libretro_cartridge_handoff)" ")" changed "${changed}")
  elseif(kind STREQUAL names-unchecked)
    string(REPLACE [==[
    jw_gameplay_ctest_names("${stdout}" "${stderr}" "${expected}" executed)
  endfunction()]==] "  endfunction()" changed "${changed}")
  elseif(kind STREQUAL policy-dropped)
    string(REPLACE "jw_verify_handoff_tests(handoff-policy" "message(STATUS" changed "${changed}")
  elseif(kind STREQUAL policy-after-build)
    string(REGEX MATCH "  jw_run_stage\\(handoff-build [^\n]*\n[^\n]*\n" build "${changed}")
    string(REPLACE "${build}" "" changed "${changed}")
    string(REPLACE "  jw_verify_handoff_tests(handoff-policy" "${build}  jw_verify_handoff_tests(handoff-policy"
      changed "${changed}")
  else()
    string(FIND "${changed}" "if(verify_libretro)\n  set(handoff_binary" first)
    string(FIND "${changed}" "set(configurations " end)
    math(EXPR length "${end} - ${first}")
    string(SUBSTRING "${changed}" ${first} ${length} lane)
    string(REPLACE "${lane}" "" changed "${changed}")
    string(REPLACE "jw_finish_run()" "${lane}jw_finish_run()" changed "${changed}")
  endif()
  if(changed STREQUAL original)
    message(FATAL_ERROR "prepared CI policy: mutation did not change ${kind}")
  endif()
  set(path "${JW_CI_TEST_DIR}/${kind}.cmake")
  jw_write_receipt("${path}" "${changed}")
  execute_process(COMMAND "${CMAKE_COMMAND}" -DJW_CI_CHECK_ONLY=ON "-DJW_VERIFY_SCRIPT=${path}" -P "${CMAKE_CURRENT_LIST_FILE}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 3)
  jw_write_receipt("${JW_CI_TEST_DIR}/${kind}.log" "result=${result}\n${output}${errors}")
  if(NOT result STREQUAL "1" OR NOT errors MATCHES "prepared CI policy")
    message(FATAL_ERROR "prepared CI policy: weakened handoff lane accepted: ${kind}")
  endif()
endforeach()
jw_write_receipt("${JW_CI_TEST_DIR}/scope.txt" "Prepared portable core/guest/installed-gameplay source policy and mutations passed. Selected macOS native host/extracted artifact, GitHub YAML parser and hosted execution are not exercised by this local check.")
