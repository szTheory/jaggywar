cmake_minimum_required(VERSION 3.20)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/VerificationRun.cmake")
# Facts the workflows and the verification script must keep. This reads text, so
# it is no YAML parser and no proof of a hosted run. Comments are dropped first,
# so a commented-out line never satisfies a rule.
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
# Brackets appear as <LB> and <RB> in normalized text.
function(require_match text pattern rule)
  if(NOT text MATCHES "${pattern}")
    message(FATAL_ERROR "prepared CI policy: ${rule}")
  endif()
endfunction()
function(forbid_match text pattern rule)
  if(text MATCHES "${pattern}")
    message(FATAL_ERROR "prepared CI policy: ${rule}")
  endif()
endfunction()
function(require_count text pattern wanted rule)
  string(REGEX MATCHALL "${pattern}" found "${text}")
  list(LENGTH found count)
  if(NOT count EQUAL wanted)
    message(FATAL_ERROR "prepared CI policy: ${rule}: ${count} instead of ${wanted}")
  endif()
endfunction()
# A named step with nothing but an optional timeout before its command, so no
# condition, shell or ignored failure can sit on it.
function(require_step text command wanted)
  require_count("${text}"
    "\n      - name: [^\n]*\n(        timeout-minutes: [0-9]+\n)?        run: ${command}\n(      - |  [^ ])"
    ${wanted} "unconditional step '${command}'")
endfunction()

# Rules for every workflow, including one added later.
function(check_any_workflow text)
  forbid_match("${text}" "pull_request_target" "pull_request_target")
  forbid_match("${text}" "continue-on-error" "ignored failure")
  forbid_match("${text}" "secrets[ \t]*[.:<]|gh release|git push|git tag|action-gh-release|publish:" "publish route or secret")
  # Actions: local, or pinned to a full commit SHA.
  string(REGEX MATCHALL "uses[\"']?[ \t]*:[^\n]*" uses "${text}")
  foreach(line IN LISTS uses)
    if(line MATCHES "^uses: \\./\\.github/workflows/[A-Za-z0-9_.-][A-Za-z0-9_.-]*$")
      continue()
    endif()
    string(REGEX REPLACE "^uses: [A-Za-z0-9_./-]+@" "" sha "${line}")
    string(LENGTH "${sha}" length)
    if(sha STREQUAL line OR NOT length EQUAL 40 OR NOT sha MATCHES "^[0-9a-f]+$")
      message(FATAL_ERROR "prepared CI policy: action not pinned to a commit: ${line}")
    endif()
  endforeach()
  string(REGEX MATCHALL "uses: actions/checkout@" checkouts "${text}")
  list(LENGTH checkouts checkout_count)
  require_count("${text}" "uses: actions/checkout@[0-9a-f]+\n        with:\n          persist-credentials: false\n"
    ${checkout_count} "checkout without persist-credentials false")
  # Read-only token.
  require_match("${text}" "\npermissions:\n  contents: read\n[^ ]" "top-level permissions must be contents read only")
  forbid_match("${text}" ":[ \t]*[\"']?write|write-all|read-all" "write or broad permission")
  # Every job that takes a runner is bounded.
  string(REGEX MATCHALL "\n    runs-on:" runners "${text}")
  list(LENGTH runners runner_count)
  require_count("${text}" "\n    timeout-minutes: ([1-9]|1[0-5])\n" ${runner_count} "job timeout of at most 15 minutes")
  # What a pull request or push runs is Linux, with no call into other platforms.
  if(text MATCHES "pull_request|\n  push:|\non:[^\n]*push|\n *- push\n")
    require_count("${text}" "runs-on: ubuntu-[0-9.]+\n" ${runner_count} "pull-request CI must be Linux only")
    forbid_match("${text}" "uses: \\./" "pull-request CI must not call another workflow")
  endif()
  # Uploads name evidence files, never a tree that could hold built binaries.
  forbid_match("${text}" "\n          path: [^|]" "upload paths must be a listed block")
  string(REGEX MATCHALL "path: \\|\n(            [^\n]*\n)+" blocks "${text}")
  foreach(block IN LISTS blocks)
    string(REGEX REPLACE "\n            [^\n]*\\.(json|log|txt)" "" rest "${block}")
    require_count("${rest}" "\n            " 0 "upload outside evidence files")
  endforeach()
endfunction()

function(jw_check_workflow path name)
  if(NOT EXISTS "${path}" OR IS_SYMLINK "${path}")
    message(FATAL_ERROR "prepared CI policy: workflow required: ${name}")
  endif()
  file(READ "${path}" text)
  normalize(text "${text}")
  check_any_workflow("${text}")
  set(permission_blocks 1)
  set(verify_command "cmake -P cmake/Verify\\.cmake")
  set(record "run: echo \"sha=\\$\\(git rev-parse HEAD\\)\" >> \"\\$GITHUB_OUTPUT\"\n")
  if(name STREQUAL "verify")
    require_match("${text}" "\n  push:\n    branches: <LB>main<RB>\n" "push CI is for main only")
    require_match("${text}" "\n  pull_request:\n" "pull requests must be verified")
    require_match("${text}" "\n  workflow_call:\n" "release gate must be able to call verify")
    require_match("${text}"
      "\n  group: verify-\\$\\{\\{ github\\.workflow \\}\\}-\\$\\{\\{ github\\.ref == 'refs/heads/main' && \\(github\\.event_name == 'push' && github\\.sha \\|\\| github\\.run_id\\) \\|\\| github\\.ref \\}\\}\n  cancel-in-progress: true\n"
      "a newer push must not cancel a main verification run")
    require_match("${text}" "value: \\$\\{\\{ jobs\\.portable\\.outputs\\.tested \\}\\}" "tested commit output")
    require_step("${text}" "sh tools/check-public-tree --history" 1)
    require_step("${text}" "${verify_command}" 1)
    require_count("${text}" "${record}" 1 "tested commit must be the checkout")
    # One aggregator for branch protection: always runs, passes only on success.
    require_step("${text}" "cmake -DJW_VERIFY_SANITIZERS=ONLY -P cmake/Verify\\.cmake" 1)
    require_count("${text}" "\n    runs-on:" 3 "a new job must be added to required")
    require_match("${text}" "\n  required:\n    needs: <LB>portable, sanitizers<RB>\n    if: \\$\\{\\{ always\\(\\) \\}\\}\n"
      "required must always run after its needs")
    require_match("${text}"
      "\n      - name: [^\n]*\n        env:\n          PORTABLE: \\$\\{\\{ needs\\.portable\\.result \\}\\}\n          SANITIZERS: \\$\\{\\{ needs\\.sanitizers\\.result \\}\\}\n        run: test \"\\$PORTABLE\" = success && test \"\\$SANITIZERS\" = success\n$"
      "required must fail unless its needs succeed")
  elseif(name STREQUAL "platform")
    require_match("${text}" "\n  macos:\n    runs-on: macos-[0-9a-z]+\n" "macOS job")
    require_match("${text}" "\n  windows:\n    runs-on: windows-[0-9a-z]+\n" "Windows job")
    forbid_match("${text}" "\n    if:" "platform jobs must not be conditional")
    require_step("${text}" "${verify_command}" 2)
    require_count("${text}" "${record}" 2 "tested commit must be the checkout")
    foreach(job macos windows)
      require_match("${text}" "\n      ${job}:\n        value: \\$\\{\\{ jobs\\.${job}\\.outputs\\.tested \\}\\}\n"
        "each platform reports its own commit")
    endforeach()
  elseif(name STREQUAL "platform-weekly")
    set(permission_blocks 2)
    require_match("${text}" "\n    permissions:\n      actions: read\n    [^ ]" "due reads actions only")
    require_match("${text}" "\n  due:\n" "due job")
    require_match("${text}" "\n  schedule:\n    - cron: " "weekly schedule")
    require_match("${text}" "\n  workflow_dispatch:\n" "manual run")
    require_match("${text}" "runs\\?branch=main&status=completed&per_page=1" "compare with the latest completed run")
    require_match("${text}" "\\|\\| last=\n          run=true\n          if <LB> \"\\$EVENT\" = schedule <RB> && <LB> \"\\$last\" = \"\\$GITHUB_SHA success\" <RB>. then run=false. fi\n          echo "
      "skip only a scheduled run after success on the same commit")
    require_count("${text}" "run=false" 1 "one way to skip")
    require_match("${text}" "\n  platforms:\n    needs: <LB>due<RB>\n    if: \\$\\{\\{ needs\\.due\\.outputs\\.run == 'true' \\}\\}\n    uses: \\./\\.github/workflows/platform\\.yml\n"
      "weekly must run the platform workflow")
  elseif(name STREQUAL "release-gate")
    require_match("${text}" "\n  workflow_call:\n" "a publish job must be able to call the gate")
    require_match("${text}" "value: \\$\\{\\{ jobs\\.gate\\.outputs\\.sha \\}\\}" "verified commit output")
    require_match("${text}" "\n  linux:\n    uses: \\./\\.github/workflows/verify\\.yml\n  platforms:\n    uses: \\./\\.github/workflows/platform\\.yml\n  gate:\n    needs: <LB>linux, platforms<RB>\n    if: \\$\\{\\{ always\\(\\) \\}\\}\n"
      "gate must run after unconditional Linux and platform jobs")
    # The whole decision step, up to the next step: nothing can be appended,
    # commented into the folded command or made conditional.
    set(decision [==[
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
      - ]==])
    string(FIND "${text}" "${decision}" at)
    if(at EQUAL -1)
      message(FATAL_ERROR "prepared CI policy: release decision step differs")
    endif()
  endif()
  require_count("${text}" "permissions" ${permission_blocks} "permission blocks")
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
  string(FIND "${text}" "if(verify_libretro AND NOT JW_VERIFY_SANITIZERS STREQUAL \"ONLY\")\n  set(handoff_binary" first)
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
if(verify_libretro AND NOT JW_VERIFY_SANITIZERS STREQUAL "ONLY")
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
    jw_check_workflow("${JW_WORKFLOW}" "${JW_WORKFLOW_NAME}")
  endif()
  return()
endif()
set(workflows "${CMAKE_CURRENT_LIST_DIR}/../.github/workflows")
foreach(name verify platform platform-weekly release-gate)
  jw_check_workflow("${workflows}/${name}.yml" "${name}")
endforeach()
file(GLOB names RELATIVE "${workflows}" "${workflows}/*.yml" "${workflows}/*.yaml")
foreach(file IN LISTS names)
  if(NOT file MATCHES "^(verify|platform|platform-weekly|release-gate)\\.yml$")
    jw_check_workflow("${workflows}/${file}" "${file}")
  endif()
endforeach()
jw_check_release_decision("${CMAKE_CURRENT_LIST_DIR}/../cmake/RequirePlatforms.cmake")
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
# Runs this script on a weakened copy, which must fail with the named rule.
function(control label expected_exit expected)
  execute_process(COMMAND "${CMAKE_COMMAND}" -DJW_CI_CHECK_ONLY=ON ${ARGN} -P "${CMAKE_CURRENT_LIST_FILE}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 3)
  jw_write_receipt("${JW_CI_TEST_DIR}/${label}.log" "result=${result}\n${output}${errors}")
  # CMake wraps long messages.
  string(REGEX REPLACE "[ \n\t]+" " " errors "${errors}")
  string(FIND "${errors}" "${expected}" at)
  if(NOT result STREQUAL "${expected_exit}" OR (expected_exit AND at EQUAL -1))
    message(FATAL_ERROR "prepared CI policy: control ${label} gave ${result}: ${errors}")
  endif()
endfunction()
# Each row is workflow|control|reviewed text|weakened text|rule.
foreach(row
    "verify|pin|checkout@1af3b93b6815bc44a9784bd300feb67ff0d1eeb3|checkout@v6|not pinned"
    "verify|write-permission|contents: read|contents: write|permissions"
    "verify|job-permission|    timeout-minutes: 15\n|    timeout-minutes: 15\n    permissions:\n      actions: read\n|permission blocks"
    "verify|pull-request-target|  pull_request:\n|  pull_request_target:\n|pull_request_target"
    "verify|credentials|persist-credentials: false|persist-credentials: true|persist-credentials"
    "verify|commented-credentials|          persist-credentials: false|          # persist-credentials: false|persist-credentials"
    "verify|secret|        run: sh tools|        env:\n          T: \${{ secrets.T }}\n        run: sh tools|publish route or secret"
    "verify|publishes|run: sh tools/check-public-tree|run: gh release create v1|publish route"
    "verify|ignore-failure|        run: cmake -P|        continue-on-error: true\n        run: cmake -P|ignored failure"
    "verify|not-linux|runs-on: ubuntu-24.04|runs-on: macos-15|Linux only"
    "verify|unbounded|    timeout-minutes: 15\n|    timeout-minutes: 360\n|job timeout"
    "verify|broad-upload|build/verification-runs/*/*.log|build/**|evidence files"
    "verify|command|run: cmake -P cmake/Verify.cmake|run: cmake -E true|unconditional step"
    "verify|skipped-step|        run: sh tools|        if: false\n        run: sh tools|unconditional step"
    "verify|no-pull-request|  pull_request:\n||pull requests"
    "verify|push-all-branches|branches: [main]|branches: ['**']|main only"
    "verify|aggregator-conditional|if: \${{ always() }}|if: \${{ success() }}|always run"
    "verify|aggregator-accepts-skip|test \"$PORTABLE\" = success|test \"$PORTABLE\" != failure|fail unless"
    "verify|aggregator-ignores|test \"$PORTABLE\" = success|test \"$PORTABLE\" = success \\|\\| true|fail unless"
    "verify|no-sanitizers|-DJW_VERIFY_SANITIZERS=ONLY |-DJW_VERIFY_SANITIZERS=OFF |unconditional step"
    "verify|aggregator-without-sanitizers|needs: [portable, sanitizers]|needs: [portable]|always run"
    "verify|aggregator-ignores-sanitizers| && test \"$SANITIZERS\" = success||fail unless"
    "platform|no-windows|  windows:\n|  windows-disabled:\n|Windows job"
    "platform|no-macos|runs-on: macos-15|runs-on: ubuntu-24.04|macOS job"
    "platform|skipped-job|    runs-on: macos-15\n|    runs-on: macos-15\n    if: false\n|conditional"
    "platform|borrowed-output|jobs.windows.outputs|jobs.macos.outputs|its own commit"
    "platform|on-pull-request|  workflow_call:\n|  pull_request:\n  workflow_call:\n|Linux only"
    "platform-weekly|on-pull-request|  workflow_dispatch:\n|  workflow_dispatch:\n  pull_request:\n|must not call"
    "platform-weekly|manual-skippable|[ \"$EVENT\" = schedule ] && ||skip only"
    "platform-weekly|older-success|status=completed|status=success|latest completed"
    "platform-weekly|unknown-history|run=true\n          if|run=false\n          if|skip only"
    "platform-weekly|broad-permission|actions: read|actions: write|write or broad"
    "verify|cancel-main|github.sha \\|\\| github.run_id|github.ref \\|\\| github.run_id|cancel a main"
    "release-gate|no-needs|needs: [linux, platforms]|needs: [linux]|gate must run"
    "release-gate|conditional-platforms|  platforms:\n    uses|  platforms:\n    if: \${{ false }}\n    uses|gate must run"
    "release-gate|reused-proof|needs.platforms.outputs.windows|github.sha|decision step"
    "release-gate|commented-command|run: >-\n|run: >-\n          #\n|decision step"
    "release-gate|appended|-P cmake/RequirePlatforms.cmake\n|-P cmake/RequirePlatforms.cmake\n          \\|\\| true\n|decision step")
  string(REPLACE "\\|" "<PIPE>" row "${row}")
  string(REPLACE "|" ";" parts "${row}|")
  list(GET parts 0 name)
  list(GET parts 1 kind)
  list(GET parts 2 reviewed)
  list(GET parts 3 weakened)
  list(GET parts 4 rule)
  foreach(text reviewed weakened)
    string(REPLACE "\\n" "\n" ${text} "${${text}}")
    string(REPLACE "<PIPE>" "|" ${text} "${${text}}")
  endforeach()
  file(READ "${workflows}/${name}.yml" original)
  string(REPLACE "\r\n" "\n" original "${original}")
  string(REPLACE "${reviewed}" "${weakened}" changed "${original}")
  if(changed STREQUAL original)
    message(FATAL_ERROR "prepared CI policy: mutation did not change ${name} ${kind}")
  endif()
  set(path "${JW_CI_TEST_DIR}/${name}-${kind}.yml")
  jw_write_receipt("${path}" "${changed}")
  control("${name}-${kind}" 1 "${rule}" "-DJW_WORKFLOW=${path}" "-DJW_WORKFLOW_NAME=${name}")
endforeach()
# A new workflow passes when it keeps the general rules, and only then.
set(added "on:\n  workflow_dispatch:\npermissions:\n  contents: read\njobs:\n  a:\n    runs-on: macos-15\n    timeout-minutes: 5\n    steps:\n      - uses: a/b@0123456789abcdef0123456789abcdef01234567\n")
jw_write_receipt("${JW_CI_TEST_DIR}/added.yml" "${added}")
control(added 0 "" "-DJW_WORKFLOW=${JW_CI_TEST_DIR}/added.yml" -DJW_WORKFLOW_NAME=added)
string(REPLACE "@0123456789abcdef0123456789abcdef01234567" "@main" added "${added}")
jw_write_receipt("${JW_CI_TEST_DIR}/added-unpinned.yml" "${added}")
control(added-unpinned 1 "not pinned" "-DJW_WORKFLOW=${JW_CI_TEST_DIR}/added-unpinned.yml" -DJW_WORKFLOW_NAME=added)
set(verify "${CMAKE_CURRENT_LIST_DIR}/../cmake/Verify.cmake")
jw_check_handoff_lane("${verify}" "${JW_CI_TEST_DIR}/lane")
file(READ "${verify}" original)
foreach(kind lane-disabled no-configure option-off no-build test-dropped
    names-unchecked policy-dropped policy-after-build lane-after-loop file-route-unchecked)
  set(changed "${original}")
  if(kind STREQUAL file-route-unchecked)
    string(REPLACE "  jw_require_file_route(" "  message(STATUS " changed "${changed}")
  elseif(kind STREQUAL lane-disabled)
    string(REPLACE "if(verify_libretro AND NOT JW_VERIFY_SANITIZERS STREQUAL \"ONLY\")\n  set(handoff_binary" "if(FALSE)\n  set(handoff_binary" changed "${changed}")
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
    string(FIND "${changed}" "if(verify_libretro AND NOT JW_VERIFY_SANITIZERS STREQUAL \"ONLY\")\n  set(handoff_binary" first)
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
