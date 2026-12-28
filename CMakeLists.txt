cmake_minimum_required(VERSION 3.20)
project(Jaggywar VERSION 0.0.0 LANGUAGES C)
include(CTest)
include(GNUInstallDirs)
option(JW_ENABLE_SANITIZERS "Enable compiler-supported address/undefined sanitizers" OFF)
option(JW_BUILD_NATIVE_HOST "Build the optional SDL3 native host" OFF)
option(JW_BUILD_LIBRETRO "Build the optional Linux x86-64 libretro core" OFF)
option(JW_LIBRETRO_CARTRIDGE_HANDOFF "Enable the internal diagnostic cartridge handoff in libretro" OFF)
option(JW_HOST_WINDOW_TRACER "Run the shown Cocoa host tracer" OFF)
option(JW_HOST_QUALIFY_INSTALLED "Qualify the relocated Release native host" OFF)
option(JW_REBUILD_DEVELOPMENT_GUEST "Actually rebuild the pinned external-tool guest twice" OFF)
set(JW_GUEST_TOOLS_DIR "" CACHE STRING "Provisioned GNU Binutils obj directory for the guest rebuild acceptance")
set(JW_GUEST_SPEC "" CACHE FILEPATH "Optional repository-owned guest metadata for an additional build/check route")
set(JW_GUEST_CHECKER "" CACHE FILEPATH "Built executable implementing IMAGE --check and IMAGE --expect-wrong")
set(JW_VERIFICATION_RUN_ID "standalone" CACHE STRING "Attribution for the current canonical verification invocation")
set(JW_HOST_TESTS)
set(JW_GAMEPLAY_TESTS)
set(JW_GAMEPLAY_INSTALLED_AVAILABLE OFF)
set(JW_GAMEPLAY_ARTIFACT_AVAILABLE OFF)
set(JW_FILE_ROUTE_TESTS jw_cli_admit jw_cli_probe jw_headless_progress jw_headless_failures jw_progress_evidence_controls jw_av_capture jw_av_evidence_controls jw_installed_consumer jw_installed_package_controls jw_installed_evidence_controls jw_installed_baseline jw_local_artifact jw_installed_development_guest jw_development_guest_controls jw_compiled_guest_headless)
set(JW_REQUIRED_TESTS jw_profile_lifecycle jw_cli_profile jw_loader jw_fixture jw_api_failures jw_cli_matrix jw_verification_controls jw_cpu_progress jw_cpu_vectors jw_fixture_rebuild jw_tom_progress jw_tom_boundaries jw_loaded_replay jw_input_matrix jw_video_fields jw_video_boundaries jw_video_expectation_controls jw_audio_transport jw_av_fixture_rebuild jw_cli_unavailable_host jw_prepared_ci jw_development_guest_rebuild jw_development_guest jw_development_guest_boundaries)
list(APPEND JW_FILE_ROUTE_TESTS jw_gameplay_controls jw_gameplay_paths jw_diagnostic_binding jw_bitmap320_capture jw_tom_capture jw_audio_file jw_exceptions_guest_headless jw_aerr_recovery_headless jw_public_tree jw_disclosure_scan jw_disclosure_scan_controls)
if(WIN32)
  set(JW_HOST_FILE_ROUTE_AVAILABLE OFF)
  set(JW_VERIFICATION_SCOPE native-with-host-admission-unavailable)
  set(JW_UNAVAILABLE_FILE_ROUTE_TESTS ${JW_FILE_ROUTE_TESTS})
else()
  set(JW_HOST_FILE_ROUTE_AVAILABLE ON)
  set(JW_VERIFICATION_SCOPE native-and-posix-file-route)
  set(JW_UNAVAILABLE_FILE_ROUTE_TESTS)
  list(APPEND JW_REQUIRED_TESTS ${JW_FILE_ROUTE_TESTS})
endif()
list(APPEND JW_REQUIRED_TESTS jw_timed_guest_rebuild jw_timed_guest jw_catch_guest_rebuild jw_catch_game jw_catch_limits jw_menu_input_guest_rebuild jw_menu_input_guest jw_menu_input_limits jw_dsp_lifecycle_guest_rebuild jw_dsp_lifecycle_guest jw_dsp_lifecycle_neutral jw_colorcard_guest_rebuild jw_colorcard_guest jw_game_replay jw_bitmap320_guest_rebuild jw_bitmap320_guest jw_exceptions_guest_rebuild jw_exceptions_guest jw_arith_ea_guest_rebuild jw_arith_ea_guest jw_aerr_recovery_guest_rebuild jw_aerr_recovery_guest jw_aerr_recovery_neutral jw_aerr_recovery_controls jw_aerr_recovery_registration jw_aerr_recovery_registration_control jw_wrap_guest_controls jw_cpu_corpus jw_cpu_corpus_controls jw_cpu_pairs jw_cpu_breadth jw_cpu_breadth_audit jw_opcode_classes jw_opcode_classes_controls jw_compiled_devices jw_compiled_devices_controls jw_compiled_guest jw_compiled_guest_controls jw_compiled_image jw_gitattributes jw_support_docs jw_cpu_support_set jw_exceptions jw_exceptions_controls jw_exceptions_identity jw_exceptions_identity_control jw_evidence_gate jw_evidence_gate_controls jw_run_field_unit)

function(jw_c_target target)
  set_target_properties(${target} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
  elseif(MSVC)
    # C4701 is a flow-analysis guess about values set under a later-checked flag;
    # C4223 rejects indexing an array in a returned struct, which C11 allows.
    target_compile_options(${target} PRIVATE /W4 /WX /wd4701 /wd4223)
    # fopen and friends are standard C here; MSVC otherwise rejects them (C4996).
    target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
  endif()
  if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    # These approximate MSVC C4244 and C4267 so the local gate catches them
    # before the weekly Windows run. Compound assignments are not covered, so
    # the Windows run remains the authority.
    target_compile_options(${target} PRIVATE -Wimplicit-int-conversion -Wshorten-64-to-32)
  endif()
  if(JW_ENABLE_SANITIZERS)
    if(NOT CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
      message(FATAL_ERROR "Sanitizer configuration unsupported by this compiler")
    endif()
    # A UBSan report must fail its test, not print and continue.
    target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
    target_link_options(${target} PRIVATE -fsanitize=address,undefined)
  endif()
endfunction()

add_library(jaggywar STATIC src/machine.c src/cpu.c src/legality.c src/devices.c src/dsp.c src/tom_cry.c src/cry_color.c src/eeprom.c)
target_include_directories(jaggywar PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include> $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
jw_c_target(jaggywar)
if(JW_LIBRETRO_CARTRIDGE_HANDOFF AND NOT JW_BUILD_LIBRETRO)
  message(FATAL_ERROR "JW_LIBRETRO_CARTRIDGE_HANDOFF requires JW_BUILD_LIBRETRO")
endif()
if(JW_BUILD_LIBRETRO)
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64)$")
    message(FATAL_ERROR "The libretro core currently supports Linux x86-64")
  endif()
  set_target_properties(jaggywar PROPERTIES POSITION_INDEPENDENT_CODE ON)
  add_library(jaggywar_libretro MODULE src/libretro/core.c)
  set_target_properties(jaggywar_libretro PROPERTIES PREFIX "")
  target_compile_definitions(jaggywar_libretro PRIVATE JW_LIBRETRO_VERSION="${PROJECT_VERSION}")
  if(JW_LIBRETRO_CARTRIDGE_HANDOFF)
    target_compile_definitions(jaggywar_libretro PRIVATE JW_LIBRETRO_CARTRIDGE_HANDOFF)
  endif()
  target_link_libraries(jaggywar_libretro PRIVATE jaggywar)
  target_link_options(jaggywar_libretro PRIVATE "LINKER:--exclude-libs,ALL")
  jw_c_target(jaggywar_libretro)
  install(TARGETS jaggywar_libretro LIBRARY DESTINATION libretro/cores COMPONENT Libretro EXCLUDE_FROM_ALL)
  if(BUILD_TESTING)
    add_executable(jw-test-libretro tests/test_libretro.c)
    target_include_directories(jw-test-libretro PRIVATE src/libretro)
    if(JW_LIBRETRO_CARTRIDGE_HANDOFF)
      # The test binary loads the handoff core, whose refusal text also names
      # JWH, so its expected literal must be built the same way.
      target_compile_definitions(jw-test-libretro PRIVATE JW_LIBRETRO_CARTRIDGE_HANDOFF)
    endif()
    target_link_libraries(jw-test-libretro PRIVATE ${CMAKE_DL_LIBS})
    jw_c_target(jw-test-libretro)
    add_test(NAME jw_libretro_gameplay COMMAND jw-test-libretro
      "$<TARGET_FILE:jaggywar_libretro>" "${CMAKE_BINARY_DIR}/catch.jgd")
    set_tests_properties(jw_libretro_gameplay PROPERTIES TIMEOUT 30 FIXTURES_REQUIRED jw_catch_image)
    list(APPEND JW_REQUIRED_TESTS jw_libretro_gameplay)
    if(JW_LIBRETRO_CARTRIDGE_HANDOFF)
      add_executable(jw-test-libretro-handoff tests/test_libretro_handoff.c)
      target_include_directories(jw-test-libretro-handoff PRIVATE src src/libretro include)
      target_link_libraries(jw-test-libretro-handoff PRIVATE ${CMAKE_DL_LIBS})
      jw_c_target(jw-test-libretro-handoff)
      add_test(NAME jw_libretro_cartridge_handoff COMMAND jw-test-libretro-handoff
        "$<TARGET_FILE:jaggywar_libretro>")
      set_tests_properties(jw_libretro_cartridge_handoff PROPERTIES TIMEOUT 30)
      list(APPEND JW_REQUIRED_TESTS jw_libretro_cartridge_handoff)
    endif()
  endif()
endif()
add_executable(jaggywar-headless tools/headless.c)
target_link_libraries(jaggywar-headless PRIVATE jaggywar)
jw_c_target(jaggywar-headless)
add_executable(jaggywar-bench tools/bench.c)
target_link_libraries(jaggywar-bench PRIVATE jaggywar)
jw_c_target(jaggywar-bench)

if(JW_BUILD_NATIVE_HOST)
  find_package(SDL3 3.4.10 EXACT CONFIG REQUIRED COMPONENTS SDL3-shared)
  get_target_property(JW_HOST_RUNTIME SDL3::SDL3-shared IMPORTED_LOCATION_RELEASE)
  get_filename_component(JW_HOST_RUNTIME "${JW_HOST_RUNTIME}" REALPATH)
  get_filename_component(JW_HOST_RUNTIME_DIR "${JW_HOST_RUNTIME}" DIRECTORY)
  set(JW_HOST_EVIDENCE_CONFIG "${CMAKE_BUILD_TYPE}" CACHE STRING "Host evidence configuration label")
  include("${CMAKE_SOURCE_DIR}/cmake/SourceCommit.cmake")
  jw_source_commit("${CMAKE_SOURCE_DIR}" JW_HOST_SOURCE_COMMIT)
  add_executable(jaggywar-host tools/host.c tools/host_runtime.c)
  target_include_directories(jaggywar-host PRIVATE tools)
  target_link_libraries(jaggywar-host PRIVATE jaggywar SDL3::SDL3-shared)
  jw_c_target(jaggywar-host)
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(jaggywar-host PRIVATE "-ffile-prefix-map=${CMAKE_SOURCE_DIR}=." "-fdebug-prefix-map=${CMAKE_BINARY_DIR}=.")
  endif()
  set_target_properties(jaggywar-host PROPERTIES INSTALL_RPATH "${JW_HOST_RUNTIME_DIR}")
  install(TARGETS jaggywar-host RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT NativeHost EXCLUDE_FROM_ALL)
  install(FILES docs/native-play.md DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/doc/jaggywar COMPONENT NativeHost EXCLUDE_FROM_ALL)
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/HostContext-$<CONFIG>.cmake" CONTENT "set(JW_HOST_RUNTIME [==[${JW_HOST_RUNTIME}]==])\nset(JW_HOST_CONFIG [==[${JW_HOST_EVIDENCE_CONFIG}]==])\nset(JW_HOST_RUNTIME_DIR [==[${JW_HOST_RUNTIME_DIR}]==])\n")
  if(BUILD_TESTING)
    # A generated runner keeps fresh local reports inside guarded build paths.
    set(host_smoke_script [==[
include("@CMAKE_SOURCE_DIR@/cmake/VerificationRun.cmake")
include("@CMAKE_SOURCE_DIR@/cmake/HostEvidence.cmake")
include("@CMAKE_BINARY_DIR@/HostContext-$<CONFIG>.cmake")
jw_begin_run("@CMAKE_BINARY_DIR@/host-evidence/@JW_VERIFICATION_RUN_ID@/${JW_HOST_DRIVER}")
get_property(directory GLOBAL PROPERTY JW_RUN_DIRECTORY)
jw_host_context("@CMAKE_SOURCE_DIR@" "@CMAKE_BINARY_DIR@" "$<TARGET_FILE:jaggywar-host>" "${JW_HOST_RUNTIME}" "@JW_VERIFICATION_RUN_ID@" "${JW_HOST_CONFIG}" before_context)
string(TIMESTAMP before "%s" UTC)
execute_process(COMMAND "@CMAKE_COMMAND@" -E env "SDL_VIDEO_DRIVER=${JW_HOST_DRIVER}" SDL_AUDIO_DRIVER=dummy
  "$<TARGET_FILE:jaggywar-host>" --verify-window "@CMAKE_BINARY_DIR@/catch.jgd"
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 12)
string(TIMESTAMP after "%s" UTC)
math(EXPR elapsed "${after}-${before}")
jw_write_receipt("${directory}/raw-report.json" "${output}")
jw_write_receipt("${directory}/stderr.log" "${error}")
jw_write_receipt("${directory}/process-result.txt" "${result}")
get_property(receipt GLOBAL PROPERTY JW_RUN_RECEIPT)
jw_json_string(quoted_result "${result}")
string(JSON receipt SET "${receipt}" stages 0 "{\"name\":\"host\",\"process_result\":${quoted_result},\"elapsed_seconds\":${elapsed}}")
if(NOT result STREQUAL "0")
  string(JSON receipt SET "${receipt}" status "\"failed\"")
endif()
set_property(GLOBAL PROPERTY JW_RUN_RECEIPT "${receipt}")
jw_save_run()
if(NOT result STREQUAL "0")
  message(FATAL_ERROR "host ${JW_HOST_DRIVER}: ${result}: ${error}; evidence ${directory}")
endif()
message(STATUS "host ${JW_HOST_DRIVER}: ${output}")
jw_host_context("@CMAKE_SOURCE_DIR@" "@CMAKE_BINARY_DIR@" "$<TARGET_FILE:jaggywar-host>" "${JW_HOST_RUNTIME}" "@JW_VERIFICATION_RUN_ID@" "${JW_HOST_CONFIG}" after_context)
if(NOT before_context STREQUAL after_context)
  message(FATAL_ERROR "host evidence: inputs changed during smoke")
endif()
set(scope dummy-seams)
if(JW_HOST_DRIVER STREQUAL cocoa)
  set(scope build-cocoa)
endif()
jw_host_bind("${output}" "${result}" "${before_context}" "${scope}" bound)
jw_write_receipt("${directory}/report.json" "${bound}")
jw_host_validate("${directory}/report.json" "${result}" "${before_context}" "${scope}")
jw_host_private_prefix("${directory}/report.json" "@CMAKE_SOURCE_DIR@" "@CMAKE_BINARY_DIR@")
if(JW_HOST_DRIVER STREQUAL dummy)
  jw_json_string(quoted "${directory}")
  jw_write_receipt("@CMAKE_BINARY_DIR@/HostDummyCurrent.json" "{\"directory\":${quoted}}")
endif()
jw_finish_run()
]==])
    string(CONFIGURE "${host_smoke_script}" host_smoke_script @ONLY)
    file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/HostSmoke-$<CONFIG>.cmake" CONTENT "${host_smoke_script}")
    target_sources(jaggywar-host PRIVATE tests/test_host_smoke.c)
    target_compile_definitions(jaggywar-host PRIVATE JW_HOST_TEST_HOOKS JW_SOURCE_COMMIT="${JW_HOST_SOURCE_COMMIT}")
    add_executable(jw-test-host-video tests/test_host_video.c tools/host_runtime.c)
    target_include_directories(jw-test-host-video PRIVATE tools)
    target_link_libraries(jw-test-host-video PRIVATE jaggywar SDL3::SDL3-shared)
    jw_c_target(jw-test-host-video)
    add_test(NAME jw_host_video COMMAND jw-test-host-video)
    set_tests_properties(jw_host_video PROPERTIES TIMEOUT 15 ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_AUDIO_DRIVER=dummy")
    add_executable(jw-test-host-audio tests/test_host_audio.c tools/host_runtime.c)
    target_include_directories(jw-test-host-audio PRIVATE tools)
    target_link_libraries(jw-test-host-audio PRIVATE jaggywar SDL3::SDL3-shared)
    jw_c_target(jw-test-host-audio)
    add_test(NAME jw_host_audio COMMAND jw-test-host-audio)
    set_tests_properties(jw_host_audio PROPERTIES TIMEOUT 15 ENVIRONMENT "SDL_AUDIO_DRIVER=dummy")
    add_executable(jw-test-host-input tests/test_host_input.c tools/host_runtime.c)
    target_include_directories(jw-test-host-input PRIVATE tools)
    target_link_libraries(jw-test-host-input PRIVATE jaggywar SDL3::SDL3-shared)
    jw_c_target(jw-test-host-input)
    add_test(NAME jw_host_input COMMAND jw-test-host-input "${CMAKE_BINARY_DIR}/catch.jgd")
    set_tests_properties(jw_host_input PROPERTIES TIMEOUT 15 FIXTURES_REQUIRED jw_catch_image ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_AUDIO_DRIVER=dummy")
    add_executable(jw-test-host-loop tests/test_host_loop.c tools/host_runtime.c)
    target_include_directories(jw-test-host-loop PRIVATE tools)
    target_link_libraries(jw-test-host-loop PRIVATE jaggywar SDL3::SDL3-shared)
    jw_c_target(jw-test-host-loop)
    add_test(NAME jw_host_loop COMMAND jw-test-host-loop "${CMAKE_BINARY_DIR}/catch.jgd")
    set_tests_properties(jw_host_loop PROPERTIES TIMEOUT 20 FIXTURES_REQUIRED jw_catch_image ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_AUDIO_DRIVER=dummy")
    add_test(NAME jw_host_controls COMMAND "${CMAKE_COMMAND}" "-DJW_HOST=$<TARGET_FILE:jaggywar-host>" "-DJW_GUEST=${CMAKE_BINARY_DIR}/catch.jgd" "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/host-controls/${JW_VERIFICATION_RUN_ID}" -P "${CMAKE_SOURCE_DIR}/tests/TestHostControls.cmake")
    set_tests_properties(jw_host_controls PROPERTIES TIMEOUT 60 FIXTURES_REQUIRED jw_catch_image)
    add_executable(jw-test-host-failures tests/test_host_failures.c tools/host_runtime.c)
    target_include_directories(jw-test-host-failures PRIVATE tools)
    target_link_libraries(jw-test-host-failures PRIVATE jaggywar SDL3::SDL3-shared)
    jw_c_target(jw-test-host-failures)
    add_test(NAME jw_host_failures COMMAND jw-test-host-failures "${CMAKE_BINARY_DIR}/catch.jgd")
    set_tests_properties(jw_host_failures PROPERTIES TIMEOUT 60 FIXTURES_REQUIRED jw_catch_image ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_AUDIO_DRIVER=dummy")
    add_test(NAME jw_host_evidence COMMAND "${CMAKE_COMMAND}" "-DJW_BINARY=${CMAKE_BINARY_DIR}" "-DJW_RUN_ID=${JW_VERIFICATION_RUN_ID}" -P "${CMAKE_SOURCE_DIR}/tests/TestHostEvidence.cmake")
    set_tests_properties(jw_host_evidence PROPERTIES TIMEOUT 30 FIXTURES_REQUIRED jw_host_dummy_report)
    if(JW_HOST_QUALIFY_INSTALLED)
      if(NOT CMAKE_BUILD_TYPE STREQUAL "Release" OR NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin" OR NOT CMAKE_SYSTEM_PROCESSOR STREQUAL "arm64")
        message(FATAL_ERROR "Installed native host qualification requires Release Darwin arm64")
      endif()
      add_test(NAME jw_host_installed COMMAND "${CMAKE_COMMAND}" "-DJW_BINARY=${CMAKE_BINARY_DIR}" "-DJW_RUN_ID=${JW_VERIFICATION_RUN_ID}" "-DJW_GUEST=${CMAKE_BINARY_DIR}/catch.jgd" -P "${CMAKE_SOURCE_DIR}/tests/TestInstalledHost.cmake")
      set_tests_properties(jw_host_installed PROPERTIES TIMEOUT 60 FIXTURES_REQUIRED jw_catch_image FIXTURES_SETUP jw_host_installed_report)
      add_test(NAME jw_gameplay_artifact COMMAND "${CMAKE_COMMAND}" "-DJW_BINARY=${CMAKE_BINARY_DIR}"
        "-DJW_CANONICAL_RUN_ID=${JW_VERIFICATION_RUN_ID}" -P "${CMAKE_SOURCE_DIR}/tests/TestGameplayArtifact.cmake")
      set_tests_properties(jw_gameplay_artifact PROPERTIES TIMEOUT 120
        FIXTURES_REQUIRED "jw_host_installed_report;jw_installed_gameplay_report;jw_catch_image" FIXTURES_SETUP jw_gameplay_artifact_report)
      add_test(NAME jw_gameplay_artifact_controls COMMAND "${CMAKE_COMMAND}" "-DJW_BINARY=${CMAKE_BINARY_DIR}"
        "-DJW_CANONICAL_RUN_ID=${JW_VERIFICATION_RUN_ID}" -DJW_GAMEPLAY_ARTIFACT_CONTROLS=ON -P "${CMAKE_SOURCE_DIR}/tests/TestGameplayArtifact.cmake")
      set_tests_properties(jw_gameplay_artifact_controls PROPERTIES TIMEOUT 120 FIXTURES_REQUIRED jw_gameplay_artifact_report)
      add_test(NAME jw_gameplay_binding COMMAND "${CMAKE_COMMAND}" "-DJW_SOURCE=${CMAKE_SOURCE_DIR}"
        "-DJW_BINARY=${CMAKE_BINARY_DIR}" "-DJW_RUN_ID=${JW_VERIFICATION_RUN_ID}" -DJW_GAMEPLAY_BINDING_MODE=ON
        -P "${CMAKE_SOURCE_DIR}/tests/TestGameplayEvidence.cmake")
      set_tests_properties(jw_gameplay_binding PROPERTIES TIMEOUT 120 FIXTURES_REQUIRED "jw_gameplay_artifact_report;jw_diagnostic_artifact;jw_installed_development_report")
      set(JW_GAMEPLAY_ARTIFACT_AVAILABLE ON)
      list(APPEND JW_GAMEPLAY_TESTS jw_gameplay_artifact jw_gameplay_artifact_controls jw_gameplay_binding)
      list(APPEND JW_REQUIRED_TESTS jw_gameplay_artifact jw_gameplay_artifact_controls jw_gameplay_binding)
    endif()
    add_test(NAME jw_host_dummy_smoke COMMAND "${CMAKE_COMMAND}" -DJW_HOST_DRIVER=dummy -P "${CMAKE_BINARY_DIR}/HostSmoke-$<CONFIG>.cmake")
    set_tests_properties(jw_host_dummy_smoke PROPERTIES TIMEOUT 15 FIXTURES_REQUIRED jw_catch_image FIXTURES_SETUP jw_host_dummy_report ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_AUDIO_DRIVER=dummy")
    if(JW_HOST_WINDOW_TRACER)
      add_test(NAME jw_host_window_tracer COMMAND "${CMAKE_COMMAND}" -DJW_HOST_DRIVER=cocoa -P "${CMAKE_BINARY_DIR}/HostSmoke-$<CONFIG>.cmake")
      set_tests_properties(jw_host_window_tracer PROPERTIES TIMEOUT 15 FIXTURES_REQUIRED jw_catch_image ENVIRONMENT "SDL_VIDEO_DRIVER=cocoa;SDL_AUDIO_DRIVER=dummy")
    endif()
  endif()
  if(BUILD_TESTING)
    set(JW_HOST_TESTS jw_host_dummy_smoke jw_host_video jw_host_audio jw_host_input jw_host_loop jw_host_failures jw_host_controls jw_host_evidence)
    if(JW_HOST_QUALIFY_INSTALLED)
      list(APPEND JW_HOST_TESTS jw_host_installed)
    endif()
    list(APPEND JW_REQUIRED_TESTS ${JW_HOST_TESTS})
  endif()
endif()

add_executable(jaggywar-av-diagnostic fixtures/av.c)
jw_c_target(jaggywar-av-diagnostic)
add_executable(jaggywar-diagnostic fixtures/diagnostic.c)
jw_c_target(jaggywar-diagnostic)
add_executable(jaggywar-wrap-guest tools/wrap_guest.c)
target_include_directories(jaggywar-wrap-guest PRIVATE include fixtures/development)
jw_c_target(jaggywar-wrap-guest)

if(BUILD_TESTING)
  # Negative control: planted undefined behaviour must stop the program.
  if(JW_ENABLE_SANITIZERS)
    add_executable(jw-test-ubsan-control tests/test_ubsan_control.c)
    jw_c_target(jw-test-ubsan-control)
    file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/UbsanControl.cmake" CONTENT "cmake_minimum_required(VERSION 3.20)
execute_process(COMMAND \"$<TARGET_FILE:jw-test-ubsan-control>\"
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 5)
if(result STREQUAL \"0\" OR NOT error MATCHES \"signed integer overflow\")
  message(FATAL_ERROR \"Planted undefined behaviour did not fail: \${result}: \${output}\${error}\")
endif()
")
    add_test(NAME jw_ubsan_control COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/UbsanControl.cmake")
    set_tests_properties(jw_ubsan_control PROPERTIES TIMEOUT 10)
    list(APPEND JW_REQUIRED_TESTS jw_ubsan_control)
  endif()
  add_library(jw-game-oracle OBJECT tests/test_game.c)
  add_library(jw-chart-oracle OBJECT tests/test_colorcard.c)
  foreach(oracle jw-game-oracle jw-chart-oracle)
    target_compile_definitions(${oracle} PRIVATE JW_ORACLE_ONLY)
    target_include_directories(${oracle} PRIVATE include)
    jw_c_target(${oracle})
  endforeach()
  add_executable(jw-test-game-replay tests/test_game_replay.c $<TARGET_OBJECTS:jw-game-oracle> $<TARGET_OBJECTS:jw-chart-oracle>)
  target_link_libraries(jw-test-game-replay PRIVATE jaggywar)
  jw_c_target(jw-test-game-replay)
  add_test(NAME jw_game_replay COMMAND jw-test-game-replay "${CMAKE_BINARY_DIR}/catch.jgd" "${CMAKE_BINARY_DIR}/colorcard.jgd")
  set_tests_properties(jw_game_replay PROPERTIES TIMEOUT 60 FIXTURES_REQUIRED "jw_catch_image;jw_colorcard_image")
  if(JW_HOST_FILE_ROUTE_AVAILABLE)
    add_test(NAME jw_gameplay_paths COMMAND "${CMAKE_COMMAND}"
      "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/gameplay-path-controls/${JW_VERIFICATION_RUN_ID}"
      -P "${CMAKE_SOURCE_DIR}/tests/TestGameplayPaths.cmake")
    set_tests_properties(jw_gameplay_paths PROPERTIES TIMEOUT 15)
    add_test(NAME jw_gameplay_controls COMMAND "${CMAKE_COMMAND}"
      "-DJW_REPLAY=$<TARGET_FILE:jw-test-game-replay>" "-DJW_GAME=${CMAKE_BINARY_DIR}/catch.jgd"
      "-DJW_CHART=${CMAKE_BINARY_DIR}/colorcard.jgd" "-DJW_CHART_CHECKER=$<TARGET_FILE:jw-test-colorcard>"
      "-DJW_CLI=$<TARGET_FILE:jaggywar-headless>" "-DJW_CANONICAL_RUN_ID=${JW_VERIFICATION_RUN_ID}"
      "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/gameplay-controls/${JW_VERIFICATION_RUN_ID}"
      -P "${CMAKE_SOURCE_DIR}/tests/TestGameplayControls.cmake")
    set_tests_properties(jw_gameplay_controls PROPERTIES TIMEOUT 60 FIXTURES_REQUIRED "jw_catch_image;jw_colorcard_image")
  endif()
  add_executable(jw-test-colorcard tests/test_colorcard.c)
  target_link_libraries(jw-test-colorcard PRIVATE jaggywar)
  jw_c_target(jw-test-colorcard)
  add_test(NAME jw_colorcard_guest_rebuild COMMAND "${CMAKE_COMMAND}"
    "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}" "-DJW_BINARY_DIR=${CMAKE_BINARY_DIR}"
    "-DJW_DEVELOPMENT_REBUILD=${JW_REBUILD_DEVELOPMENT_GUEST}" "-DJW_GUEST_TOOLS_DIR=${JW_GUEST_TOOLS_DIR}"
    "-DJW_CANONICAL_RUN_ID=${JW_VERIFICATION_RUN_ID}"
    "-DJW_GUEST_SPEC=${CMAKE_SOURCE_DIR}/fixtures/development/colorcard.cmake"
    "-DJW_GUEST_CHECKER=$<TARGET_FILE:jw-test-colorcard>" "-DJW_WRAP_GUEST=$<TARGET_FILE:jaggywar-wrap-guest>"
    -P "${CMAKE_SOURCE_DIR}/cmake/BuildDevelopmentGuest.cmake")
  set_tests_properties(jw_colorcard_guest_rebuild PROPERTIES TIMEOUT 60 FIXTURES_SETUP jw_colorcard_image)
  add_test(NAME jw_colorcard_guest COMMAND jw-test-colorcard "${CMAKE_BINARY_DIR}/colorcard.jgd" --check "${CMAKE_BINARY_DIR}/colorcard-guest-manifest.txt")
  set_tests_properties(jw_colorcard_guest PROPERTIES TIMEOUT 60 FIXTURES_REQUIRED jw_colorcard_image)
  add_executable(jw-test-bitmap320 tests/test_bitmap320.c)
  target_link_libraries(jw-test-bitmap320 PRIVATE jaggywar)
  jw_c_target(jw-test-bitmap320)
  add_test(NAME jw_bitmap320_guest_rebuild COMMAND "${CMAKE_COMMAND}"
    "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}" "-DJW_BINARY_DIR=${CMAKE_BINARY_DIR}"
    "-DJW_DEVELOPMENT_REBUILD=${JW_REBUILD_DEVELOPMENT_GUEST}" "-DJW_GUEST_TOOLS_DIR=${JW_GUEST_TOOLS_DIR}"
    "-DJW_CANONICAL_RUN_ID=${JW_VERIFICATION_RUN_ID}"
    "-DJW_GUEST_SPEC=${CMAKE_SOURCE_DIR}/fixtures/development/bitmap320.cmake"
    "-DJW_GUEST_CHECKER=$<TARGET_FILE:jw-test-bitmap320>" "-DJW_WRAP_GUEST=$<TARGET_FILE:jaggywar-wrap-guest>"
    -P "${CMAKE_SOURCE_DIR}/cmake/BuildDevelopmentGuest.cmake")
  set_tests_properties(jw_bitmap320_guest_rebuild PROPERTIES TIMEOUT 60 FIXTURES_SETUP jw_bitmap320_image)
  add_test(NAME jw_bitmap320_guest COMMAND jw-test-bitmap320 "${CMAKE_BINARY_DIR}/bitmap320.jgd" --check)
  set_tests_properties(jw_bitmap320_guest PROPERTIES TIMEOUT 60 FIXTURES_REQUIRED jw_bitmap320_image)
  add_executable(jw-test-exceptions-guest tests/test_exceptions_guest.c)
  target_link_libraries(jw-test-exceptions-guest PRIVATE jaggywar)
  jw_c_target(jw-test-exceptions-guest)
  add_test(NAME jw_exceptions_guest_rebuild COMMAND "${CMAKE_COMMAND}"
    "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}" "-DJW_BINARY_DIR=${CMAKE_BINARY_DIR}"
    "-DJW_DEVELOPMENT_REBUILD=${JW_REBUILD_DEVELOPMENT_GUEST}" "-DJW_GUEST_TOOLS_DIR=${JW_GUEST_TOOLS_DIR}"
    "-DJW_CANONICAL_RUN_ID=${JW_VERIFICATION_RUN_ID}"
    "-DJW_GUEST_SPEC=${CMAKE_SOURCE_DIR}/fixtures/development/exceptions.cmake"
    "-DJW_GUEST_CHECKER=$<TARGET_FILE:jw-test-exceptions-guest>" "-DJW_WRAP_GUEST=$<TARGET_FILE:jaggywar-wrap-guest>"
    -P "${CMAKE_SOURCE_DIR}/cmake/BuildDevelopmentGuest.cmake")
  set_tests_properties(jw_exceptions_guest_rebuild PROPERTIES TIMEOUT 60 FIXTURES_SETUP jw_exceptions_image)
  add_test(NAME jw_exceptions_guest COMMAND jw-test-exceptions-guest "${CMAKE_BINARY_DIR}/exceptions.jgd" --check)
  set_tests_properties(jw_exceptions_guest PROPERTIES TIMEOUT 60 FIXTURES_REQUIRED jw_exceptions_image)
  add_executable(jw-test-arith-ea-guest tests/test_arith_ea_guest.c)
  target_link_libraries(jw-test-arith-ea-guest PRIVATE jaggywar)
  jw_c_target(jw-test-arith-ea-guest)
  add_test(NAME jw_arith_ea_guest_rebuild COMMAND "${CMAKE_COMMAND}"
    "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}" "-DJW_BINARY_DIR=${CMAKE_BINARY_DIR}"
    "-DJW_DEVELOPMENT_REBUILD=${JW_REBUILD_DEVELOPMENT_GUEST}" "-DJW_GUEST_TOOLS_DIR=${JW_GUEST_TOOLS_DIR}"
    "-DJW_CANONICAL_RUN_ID=${JW_VERIFICATION_RUN_ID}"
    "-DJW_GUEST_SPEC=${CMAKE_SOURCE_DIR}/fixtures/development/arith_ea.cmake"
    "-DJW_GUEST_CHECKER=$<TARGET_FILE:jw-test-arith-ea-guest>" "-DJW_WRAP_GUEST=$<TARGET_FILE:jaggywar-wrap-guest>"
    -P "${CMAKE_SOURCE_DIR}/cmake/BuildDevelopmentGuest.cmake")
  set_tests_properties(jw_arith_ea_guest_rebuild PROPERTIES TIMEOUT 60 FIXTURES_SETUP jw_arith_ea_image)
  add_test(NAME jw_arith_ea_guest COMMAND jw-test-arith-ea-guest "${CMAKE_BINARY_DIR}/arith_ea.jgd" --check)
  set_tests_properties(jw_arith_ea_guest PROPERTIES TIMEOUT 60 FIXTURES_REQUIRED jw_arith_ea_image)
  add_executable(jw-test-aerr-recovery tests/test_aerr_recovery.c)
  target_link_libraries(jw-test-aerr-recovery PRIVATE jaggywar)
  jw_c_target(jw-test-aerr-recovery)
  add_test(NAME jw_aerr_recovery_guest_rebuild COMMAND "${CMAKE_COMMAND}"
    "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}" "-DJW_BINARY_DIR=${CMAKE_BINARY_DIR}"
    "-DJW_DEVELOPMENT_REBUILD=${JW_REBUILD_DEVELOPMENT_GUEST}" "-DJW_GUEST_TOOLS_DIR=${JW_GUEST_TOOLS_DIR}"
    "-DJW_CANONICAL_RUN_ID=${JW_VERIFICATION_RUN_ID}"
    "-DJW_GUEST_SPEC=${CMAKE_SOURCE_DIR}/fixtures/development/aerr_recovery.cmake"
    "-DJW_GUEST_CHECKER=$<TARGET_FILE:jw-test-aerr-recovery>" "-DJW_WRAP_GUEST=$<TARGET_FILE:jaggywar-wrap-guest>"
    -P "${CMAKE_SOURCE_DIR}/cmake/BuildDevelopmentGuest.cmake")
  set_tests_properties(jw_aerr_recovery_guest_rebuild PROPERTIES TIMEOUT 60 FIXTURES_SETUP jw_aerr_recovery_image FIXTURES_REQUIRED jw_aerr_recovery_registration)
  add_test(NAME jw_aerr_recovery_guest COMMAND jw-test-aerr-recovery "${CMAKE_BINARY_DIR}/aerr_recovery.jgd" --check)
  set_tests_properties(jw_aerr_recovery_guest PROPERTIES TIMEOUT 60 FIXTURES_REQUIRED jw_aerr_recovery_image)
  add_test(NAME jw_aerr_recovery_neutral COMMAND jw-test-aerr-recovery "${CMAKE_BINARY_DIR}/aerr_recovery.jgd" --neutral)
  set_tests_properties(jw_aerr_recovery_neutral PROPERTIES TIMEOUT 60 FIXTURES_REQUIRED jw_aerr_recovery_image)
  # The planted-wrong log word and the +4/+8 stacked-PC modes must each exit 1
  # with the semantic marker, so the oracle cannot be satisfied by copying the
  # emulator's output. The recipe's own --expect-wrong control stays independent.
  set(JW_AERR_RECOVERY_CONTROLS "--expect-wrong" "--expect-offset4" "--expect-offset8")
  set(JW_AERR_RECOVERY_CONTROL_SCRIPT "cmake_minimum_required(VERSION 3.20)\n")
  foreach(control IN LISTS JW_AERR_RECOVERY_CONTROLS)
    string(APPEND JW_AERR_RECOVERY_CONTROL_SCRIPT "execute_process(COMMAND \"$<TARGET_FILE:jw-test-aerr-recovery>\" \"${CMAKE_BINARY_DIR}/aerr_recovery.jgd\" ${control}
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 30)
if(NOT result STREQUAL \"1\" OR NOT error MATCHES \"JW_GUEST_SEMANTIC_MISMATCH:\")
  message(FATAL_ERROR \"Control ${control} was not rejected: \${result}: \${output}\${error}\")
endif()
")
  endforeach()
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/AerrRecoveryControls.cmake" CONTENT "${JW_AERR_RECOVERY_CONTROL_SCRIPT}")
  add_test(NAME jw_aerr_recovery_controls COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/AerrRecoveryControls.cmake")
  set_tests_properties(jw_aerr_recovery_controls PROPERTIES TIMEOUT 60 FIXTURES_REQUIRED jw_aerr_recovery_image)
  # The registration preflight runs as its own fixture setup before the rebuild,
  # so a missing build, gate or verification list fails early instead of the
  # guest silently never running. Its control mutates copies of the wiring files
  # and requires each deletion to be rejected.
  add_test(NAME jw_aerr_recovery_registration COMMAND "${CMAKE_COMMAND}"
    "-DJW_ROOT=${CMAKE_SOURCE_DIR}" "-DJW_GUEST_ID=aerr_recovery"
    -P "${CMAKE_SOURCE_DIR}/cmake/CheckGuestRegistration.cmake")
  set_tests_properties(jw_aerr_recovery_registration PROPERTIES TIMEOUT 15 FIXTURES_SETUP jw_aerr_recovery_registration)
  add_test(NAME jw_aerr_recovery_registration_control COMMAND "${CMAKE_COMMAND}"
    "-DJW_ROOT=${CMAKE_SOURCE_DIR}"
    "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/aerr-registration-control/${JW_VERIFICATION_RUN_ID}"
    -P "${CMAKE_SOURCE_DIR}/tests/TestAerrRecoveryRegistration.cmake")
  set_tests_properties(jw_aerr_recovery_registration_control PROPERTIES TIMEOUT 30)
  if(JW_HOST_FILE_ROUTE_AVAILABLE)
    add_test(NAME jw_aerr_recovery_headless COMMAND "${CMAKE_COMMAND}"
      "-DJW_CLI=$<TARGET_FILE:jaggywar-headless>" "-DJW_IMAGE=${CMAKE_BINARY_DIR}/aerr_recovery.jgd"
      "-DJW_CHECKER=$<TARGET_FILE:jw-test-aerr-recovery>"
      "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/aerr-recovery-headless/${JW_VERIFICATION_RUN_ID}"
      -P "${CMAKE_SOURCE_DIR}/tests/TestAerrRecoveryHeadless.cmake")
    set_tests_properties(jw_aerr_recovery_headless PROPERTIES TIMEOUT 30 FIXTURES_REQUIRED jw_aerr_recovery_image)
  endif()
  if(JW_HOST_FILE_ROUTE_AVAILABLE)
    add_test(NAME jw_exceptions_guest_headless COMMAND "${CMAKE_COMMAND}"
      "-DJW_CLI=$<TARGET_FILE:jaggywar-headless>" "-DJW_IMAGE=${CMAKE_BINARY_DIR}/exceptions.jgd"
      "-DJW_CHECKER=$<TARGET_FILE:jw-test-exceptions-guest>"
      "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/exceptions-headless/${JW_VERIFICATION_RUN_ID}"
      -P "${CMAKE_SOURCE_DIR}/tests/TestExceptionsHeadless.cmake")
    set_tests_properties(jw_exceptions_guest_headless PROPERTIES TIMEOUT 30 FIXTURES_REQUIRED jw_exceptions_image)
  endif()
  if(JW_HOST_FILE_ROUTE_AVAILABLE)
    add_test(NAME jw_bitmap320_capture COMMAND "${CMAKE_COMMAND}"
      "-DJW_CLI=$<TARGET_FILE:jaggywar-headless>" "-DJW_IMAGE=${CMAKE_BINARY_DIR}/bitmap320.jgd"
      "-DJW_CHECKER=$<TARGET_FILE:jw-test-bitmap320>"
      "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/bitmap320-capture/${JW_VERIFICATION_RUN_ID}"
      -P "${CMAKE_SOURCE_DIR}/tests/TestBitmap320Capture.cmake")
    set_tests_properties(jw_bitmap320_capture PROPERTIES TIMEOUT 30 FIXTURES_REQUIRED jw_bitmap320_image)
  endif()
  if(JW_HOST_FILE_ROUTE_AVAILABLE)
    add_test(NAME jw_compiled_guest_headless COMMAND "${CMAKE_COMMAND}" -DJW_MODE=headless
      "-DJW_WRAP_GUEST=$<TARGET_FILE:jaggywar-wrap-guest>" "-DJW_CLI=$<TARGET_FILE:jaggywar-headless>"
      "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
      "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/compiled-guest-headless/${JW_VERIFICATION_RUN_ID}"
      -P "${CMAKE_SOURCE_DIR}/tests/TestCompiledGuest.cmake")
    set_tests_properties(jw_compiled_guest_headless PROPERTIES TIMEOUT 30)
  endif()
  # The host oracle compiles the recorded hello.c. Its stand-in jaguar.h comes
  # first, and the upstream C library headers stay off the include path.
  add_executable(jw-test-compiled tests/test_compiled.c)
  target_include_directories(jw-test-compiled PRIVATE tests/compiled fixtures/compiled/jaguar-tools/examples)
  target_link_libraries(jw-test-compiled PRIVATE jaggywar)
  jw_c_target(jw-test-compiled)
  foreach(mode api controls)
    set(name jw_compiled_guest)
    if(mode STREQUAL "controls")
      set(name jw_compiled_guest_controls)
    endif()
    add_test(NAME ${name} COMMAND "${CMAKE_COMMAND}" -DJW_MODE=${mode}
      "-DJW_WRAP_GUEST=$<TARGET_FILE:jaggywar-wrap-guest>" "-DJW_CHECKER=$<TARGET_FILE:jw-test-compiled>"
      "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
      "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/compiled-guest-${mode}/${JW_VERIFICATION_RUN_ID}"
      -P "${CMAKE_SOURCE_DIR}/tests/TestCompiledGuest.cmake")
    set_tests_properties(${name} PROPERTIES TIMEOUT 60)
  endforeach()
  add_test(NAME jw_wrap_guest_controls COMMAND "${CMAKE_COMMAND}"
    "-DJW_WRAP_GUEST=$<TARGET_FILE:jaggywar-wrap-guest>" "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
    "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/wrap-guest-controls/${JW_VERIFICATION_RUN_ID}"
    -P "${CMAKE_SOURCE_DIR}/tests/TestWrapGuest.cmake")
  set_tests_properties(jw_wrap_guest_controls PROPERTIES TIMEOUT 30)
  add_executable(jw-test-compiled-image tests/test_compiled_image.c)
  jw_c_target(jw-test-compiled-image)
  add_test(NAME jw_compiled_image COMMAND "${CMAKE_COMMAND}"
    "-DJW_WRAP_GUEST=$<TARGET_FILE:jaggywar-wrap-guest>" "-DJW_CHECKER=$<TARGET_FILE:jw-test-compiled-image>"
    "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
    "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/compiled-image/${JW_VERIFICATION_RUN_ID}"
    -P "${CMAKE_SOURCE_DIR}/tests/TestCompiledImage.cmake")
  set_tests_properties(jw_compiled_image PROPERTIES TIMEOUT 30)
  add_test(NAME jw_gitattributes COMMAND "${CMAKE_COMMAND}"
    "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
    "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/gitattributes/${JW_VERIFICATION_RUN_ID}"
    -P "${CMAKE_SOURCE_DIR}/tests/TestGitAttributes.cmake")
  set_tests_properties(jw_gitattributes PROPERTIES TIMEOUT 60)
  if(JW_HOST_FILE_ROUTE_AVAILABLE)
    add_test(NAME jw_public_tree COMMAND "${CMAKE_COMMAND}"
      "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
      "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/public-tree/${JW_VERIFICATION_RUN_ID}"
      -P "${CMAKE_SOURCE_DIR}/tests/TestPublicTree.cmake")
    set_tests_properties(jw_public_tree PROPERTIES TIMEOUT 60)
    # The disclosure scan is a sibling of the public-tree path check: it reads
    # the bounded prose, CI and header sets and fails on a new address, opcode or
    # digest shape. The controls run the same scan over copied, mutated trees.
    add_test(NAME jw_disclosure_scan COMMAND "${CMAKE_COMMAND}"
      "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
      "-DJW_MODE=check"
      -P "${CMAKE_SOURCE_DIR}/tests/TestDisclosureScan.cmake")
    set_tests_properties(jw_disclosure_scan PROPERTIES TIMEOUT 60)
    add_test(NAME jw_disclosure_scan_controls COMMAND "${CMAKE_COMMAND}"
      "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
      "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/disclosure-scan/${JW_VERIFICATION_RUN_ID}"
      -P "${CMAKE_SOURCE_DIR}/tests/TestDisclosureScan.cmake")
    set_tests_properties(jw_disclosure_scan_controls PROPERTIES TIMEOUT 60)
  endif()
  add_test(NAME jw_support_docs COMMAND "${CMAKE_COMMAND}"
    "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
    "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/support-docs/${JW_VERIFICATION_RUN_ID}"
    -P "${CMAKE_SOURCE_DIR}/tests/TestSupportDocs.cmake")
  set_tests_properties(jw_support_docs PROPERTIES TIMEOUT 30)
  # The run/field unit check measures fields per run on the deterministic NTSC
  # handoff fixture and validates the public progress projection.
  add_executable(jw-test-run-field tests/test_run_field.c)
  target_include_directories(jw-test-run-field PRIVATE src)
  target_link_libraries(jw-test-run-field PRIVATE jaggywar)
  jw_c_target(jw-test-run-field)
  add_test(NAME jw_run_field_unit COMMAND "${CMAKE_COMMAND}"
    "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
    "-DJW_HARNESS=$<TARGET_FILE:jw-test-run-field>"
    "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/run-field-unit/${JW_VERIFICATION_RUN_ID}"
    -P "${CMAKE_SOURCE_DIR}/tests/TestRunFieldUnit.cmake")
  set_tests_properties(jw_run_field_unit PROPERTIES TIMEOUT 60)
  add_test(NAME jw_cpu_support_set COMMAND "${CMAKE_COMMAND}"
    "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
    "-DJW_CLASSES=$<TARGET_FILE:jw-test-opcode-classes>"
    "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/cpu-support-set/${JW_VERIFICATION_RUN_ID}"
    -P "${CMAKE_SOURCE_DIR}/tests/TestCpuSupportSet.cmake")
  set_tests_properties(jw_cpu_support_set PROPERTIES TIMEOUT 60)
  # The file-level evidence gate runs on the real tree; its controls run the same
  # script over copied and mutated scratch trees.
  add_test(NAME jw_evidence_gate COMMAND "${CMAKE_COMMAND}"
    "-DJW_ROOT=${CMAKE_SOURCE_DIR}" "-DJW_MODE=check"
    -P "${CMAKE_SOURCE_DIR}/cmake/EvidenceGate.cmake")
  set_tests_properties(jw_evidence_gate PROPERTIES TIMEOUT 30)
  add_test(NAME jw_evidence_gate_controls COMMAND "${CMAKE_COMMAND}"
    "-DJW_ROOT=${CMAKE_SOURCE_DIR}"
    "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/evidence-gate/${JW_VERIFICATION_RUN_ID}"
    -P "${CMAKE_SOURCE_DIR}/tests/TestEvidenceGate.cmake")
  set_tests_properties(jw_evidence_gate_controls PROPERTIES TIMEOUT 60)
  add_executable(jw-test-game tests/test_game.c)
  target_link_libraries(jw-test-game PRIVATE jaggywar)
  jw_c_target(jw-test-game)
  add_test(NAME jw_catch_guest_rebuild COMMAND "${CMAKE_COMMAND}"
    "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}" "-DJW_BINARY_DIR=${CMAKE_BINARY_DIR}"
    "-DJW_DEVELOPMENT_REBUILD=${JW_REBUILD_DEVELOPMENT_GUEST}" "-DJW_GUEST_TOOLS_DIR=${JW_GUEST_TOOLS_DIR}"
    "-DJW_CANONICAL_RUN_ID=${JW_VERIFICATION_RUN_ID}"
    "-DJW_GUEST_SPEC=${CMAKE_SOURCE_DIR}/fixtures/development/catch.cmake"
    "-DJW_GUEST_CHECKER=$<TARGET_FILE:jw-test-game>" "-DJW_WRAP_GUEST=$<TARGET_FILE:jaggywar-wrap-guest>"
    -P "${CMAKE_SOURCE_DIR}/cmake/BuildDevelopmentGuest.cmake")
  set_tests_properties(jw_catch_guest_rebuild PROPERTIES TIMEOUT 60 FIXTURES_SETUP jw_catch_image)
  add_test(NAME jw_catch_game COMMAND jw-test-game "${CMAKE_BINARY_DIR}/catch.jgd" --check)
  add_test(NAME jw_catch_limits COMMAND jw-test-game "${CMAKE_BINARY_DIR}/catch.jgd" --limits "${CMAKE_BINARY_DIR}/catch-guest-manifest.txt")
  set_tests_properties(jw_catch_game jw_catch_limits PROPERTIES TIMEOUT 60 FIXTURES_REQUIRED jw_catch_image)
  add_executable(jw-test-menu-input tests/test_menu_input.c)
  target_link_libraries(jw-test-menu-input PRIVATE jaggywar)
  jw_c_target(jw-test-menu-input)
  add_test(NAME jw_menu_input_guest_rebuild COMMAND "${CMAKE_COMMAND}"
    "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}" "-DJW_BINARY_DIR=${CMAKE_BINARY_DIR}"
    "-DJW_DEVELOPMENT_REBUILD=${JW_REBUILD_DEVELOPMENT_GUEST}" "-DJW_GUEST_TOOLS_DIR=${JW_GUEST_TOOLS_DIR}"
    "-DJW_CANONICAL_RUN_ID=${JW_VERIFICATION_RUN_ID}"
    "-DJW_GUEST_SPEC=${CMAKE_SOURCE_DIR}/fixtures/development/menu_input.cmake"
    "-DJW_GUEST_CHECKER=$<TARGET_FILE:jw-test-menu-input>" "-DJW_WRAP_GUEST=$<TARGET_FILE:jaggywar-wrap-guest>"
    -P "${CMAKE_SOURCE_DIR}/cmake/BuildDevelopmentGuest.cmake")
  set_tests_properties(jw_menu_input_guest_rebuild PROPERTIES TIMEOUT 60 FIXTURES_SETUP jw_menu_input_image)
  add_test(NAME jw_menu_input_guest COMMAND jw-test-menu-input "${CMAKE_BINARY_DIR}/menu_input.jgd" --check)
  set_tests_properties(jw_menu_input_guest PROPERTIES TIMEOUT 60 FIXTURES_REQUIRED jw_menu_input_image)
  add_test(NAME jw_menu_input_limits COMMAND jw-test-menu-input "${CMAKE_BINARY_DIR}/menu_input.jgd" --limits "${CMAKE_BINARY_DIR}/menu_input-guest-manifest.txt")
  set_tests_properties(jw_menu_input_limits PROPERTIES TIMEOUT 60 FIXTURES_REQUIRED jw_menu_input_image)
  add_executable(jw-test-dsp-lifecycle tests/test_dsp_lifecycle.c)
  target_link_libraries(jw-test-dsp-lifecycle PRIVATE jaggywar)
  jw_c_target(jw-test-dsp-lifecycle)
  add_test(NAME jw_dsp_lifecycle_guest_rebuild COMMAND "${CMAKE_COMMAND}"
    "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}" "-DJW_BINARY_DIR=${CMAKE_BINARY_DIR}"
    "-DJW_DEVELOPMENT_REBUILD=${JW_REBUILD_DEVELOPMENT_GUEST}" "-DJW_GUEST_TOOLS_DIR=${JW_GUEST_TOOLS_DIR}"
    "-DJW_CANONICAL_RUN_ID=${JW_VERIFICATION_RUN_ID}"
    "-DJW_GUEST_SPEC=${CMAKE_SOURCE_DIR}/fixtures/development/dsp_lifecycle.cmake"
    "-DJW_GUEST_CHECKER=$<TARGET_FILE:jw-test-dsp-lifecycle>" "-DJW_WRAP_GUEST=$<TARGET_FILE:jaggywar-wrap-guest>"
    -P "${CMAKE_SOURCE_DIR}/cmake/BuildDevelopmentGuest.cmake")
  set_tests_properties(jw_dsp_lifecycle_guest_rebuild PROPERTIES TIMEOUT 60 FIXTURES_SETUP jw_dsp_lifecycle_image)
  add_test(NAME jw_dsp_lifecycle_guest COMMAND jw-test-dsp-lifecycle "${CMAKE_BINARY_DIR}/dsp_lifecycle.jgd" --check)
  set_tests_properties(jw_dsp_lifecycle_guest PROPERTIES TIMEOUT 60 FIXTURES_REQUIRED jw_dsp_lifecycle_image)
  add_test(NAME jw_dsp_lifecycle_neutral COMMAND jw-test-dsp-lifecycle "${CMAKE_BINARY_DIR}/dsp_lifecycle.jgd" --neutral)
  set_tests_properties(jw_dsp_lifecycle_neutral PROPERTIES TIMEOUT 60 FIXTURES_REQUIRED jw_dsp_lifecycle_image)
  add_executable(jw-test-guest tests/test_guest.c)
  target_link_libraries(jw-test-guest PRIVATE jaggywar)
  jw_c_target(jw-test-guest)
  add_executable(jw-test-timed tests/test_timed_guest.c)
  target_link_libraries(jw-test-timed PRIVATE jaggywar)
  jw_c_target(jw-test-timed)
  add_test(NAME jw_timed_guest_rebuild COMMAND "${CMAKE_COMMAND}"
    "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}" "-DJW_BINARY_DIR=${CMAKE_BINARY_DIR}"
    "-DJW_DEVELOPMENT_REBUILD=${JW_REBUILD_DEVELOPMENT_GUEST}" "-DJW_GUEST_TOOLS_DIR=${JW_GUEST_TOOLS_DIR}"
    "-DJW_CANONICAL_RUN_ID=${JW_VERIFICATION_RUN_ID}"
    "-DJW_GUEST_SPEC=${CMAKE_SOURCE_DIR}/fixtures/development/timed.cmake"
    "-DJW_GUEST_CHECKER=$<TARGET_FILE:jw-test-timed>" "-DJW_WRAP_GUEST=$<TARGET_FILE:jaggywar-wrap-guest>"
    -P "${CMAKE_SOURCE_DIR}/cmake/BuildDevelopmentGuest.cmake")
  set_tests_properties(jw_timed_guest_rebuild PROPERTIES TIMEOUT 60 FIXTURES_SETUP jw_timed_image)
  add_test(NAME jw_timed_guest COMMAND jw-test-timed "${CMAKE_BINARY_DIR}/timed.jgd" --check)
  set_tests_properties(jw_timed_guest PROPERTIES TIMEOUT 60 FIXTURES_REQUIRED jw_timed_image)
  add_test(NAME jw_development_guest_rebuild COMMAND "${CMAKE_COMMAND}"
    "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}" "-DJW_BINARY_DIR=${CMAKE_BINARY_DIR}"
    "-DJW_DEVELOPMENT_REBUILD=${JW_REBUILD_DEVELOPMENT_GUEST}"
    "-DJW_GUEST_TOOLS_DIR=${JW_GUEST_TOOLS_DIR}"
    "-DJW_CANONICAL_RUN_ID=${JW_VERIFICATION_RUN_ID}"
    "-DJW_WRAP_GUEST=$<TARGET_FILE:jaggywar-wrap-guest>"
    "-DJW_TEST_GUEST=$<TARGET_FILE:jw-test-guest>"
    -P "${CMAKE_SOURCE_DIR}/cmake/BuildDevelopmentGuest.cmake")
  set_tests_properties(jw_development_guest_rebuild PROPERTIES TIMEOUT 60 FIXTURES_SETUP jw_development_images)
  add_test(NAME jw_development_guest COMMAND "$<TARGET_FILE:jw-test-guest>"
    "${CMAKE_BINARY_DIR}/development.jgd" --expect-d0 42)
  set_tests_properties(jw_development_guest PROPERTIES TIMEOUT 10 FIXTURES_REQUIRED jw_development_images)
  add_test(NAME jw_development_guest_boundaries COMMAND "$<TARGET_FILE:jw-test-guest>"
    --boundaries "${CMAKE_BINARY_DIR}/development.jgd")
  set_tests_properties(jw_development_guest_boundaries PROPERTIES TIMEOUT 20 FIXTURES_REQUIRED jw_development_images)
  # The minimal route above remains independent. Later authored guests use this
  # same recipe with their own source/byte identities and executable checker.
  if(JW_GUEST_SPEC)
    add_test(NAME jw_spec_guest_rebuild COMMAND "${CMAKE_COMMAND}"
      "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}" "-DJW_BINARY_DIR=${CMAKE_BINARY_DIR}"
      "-DJW_DEVELOPMENT_REBUILD=${JW_REBUILD_DEVELOPMENT_GUEST}"
      "-DJW_GUEST_TOOLS_DIR=${JW_GUEST_TOOLS_DIR}" "-DJW_CANONICAL_RUN_ID=${JW_VERIFICATION_RUN_ID}"
      "-DJW_GUEST_SPEC=${JW_GUEST_SPEC}" "-DJW_GUEST_CHECKER=${JW_GUEST_CHECKER}"
      "-DJW_WRAP_GUEST=$<TARGET_FILE:jaggywar-wrap-guest>"
      -P "${CMAKE_SOURCE_DIR}/cmake/BuildDevelopmentGuest.cmake")
    set_tests_properties(jw_spec_guest_rebuild PROPERTIES TIMEOUT 60)
  endif()
  if(JW_HOST_FILE_ROUTE_AVAILABLE)
    # This POSIX evidence suite compiles compiler-flag-specific helpers and creates symlinks.
    add_test(NAME jw_development_guest_controls COMMAND "${CMAKE_COMMAND}"
      "-DJW_SOURCE_DIR=${CMAKE_SOURCE_DIR}" "-DJW_BINARY_DIR=${CMAKE_BINARY_DIR}"
      "-DJW_PROJECT_ROOT=${CMAKE_SOURCE_DIR}" "-DJW_DEVELOPMENT_REBUILD=${JW_REBUILD_DEVELOPMENT_GUEST}"
      "-DJW_GUEST_TOOLS_DIR=${JW_GUEST_TOOLS_DIR}" "-DJW_CANONICAL_RUN_ID=${JW_VERIFICATION_RUN_ID}"
      "-DJW_WRAP_GUEST=$<TARGET_FILE:jaggywar-wrap-guest>" "-DJW_TEST_GUEST=$<TARGET_FILE:jw-test-guest>"
      "-DJW_CMAKE_COMMAND=${CMAKE_COMMAND}" "-DJW_C_COMPILER=${CMAKE_C_COMPILER}"
      -P "${CMAKE_SOURCE_DIR}/tests/TestDevelopmentGuest.cmake")
    set_tests_properties(jw_development_guest_controls PROPERTIES TIMEOUT 120 FIXTURES_REQUIRED jw_development_images)
  endif()
  add_test(NAME jw_prepared_ci COMMAND "${CMAKE_COMMAND}" "-DJW_CI_TEST_DIR=${CMAKE_BINARY_DIR}/prepared-ci/${JW_VERIFICATION_RUN_ID}" -P "${CMAKE_SOURCE_DIR}/tests/TestPreparedCi.cmake")
  set_tests_properties(jw_prepared_ci PROPERTIES TIMEOUT 10)
  if(JW_HOST_FILE_ROUTE_AVAILABLE)
    add_test(NAME jw_installed_consumer COMMAND "${CMAKE_COMMAND}"
      "-DJW_BINARY=${CMAKE_BINARY_DIR}" "-DJW_CONFIG=$<CONFIG>" "-DJW_COMPILER=${CMAKE_C_COMPILER}"
      "-DJW_SANITIZERS=${JW_ENABLE_SANITIZERS}" -P "${CMAKE_SOURCE_DIR}/tests/TestInstalledConsumer.cmake")
    set_tests_properties(jw_installed_consumer PROPERTIES TIMEOUT 120 FIXTURES_REQUIRED jw_av_images FIXTURES_SETUP jw_installed_package)
    if(CMAKE_BUILD_TYPE STREQUAL "Release")
      add_test(NAME jw_installed_gameplay COMMAND "${CMAKE_COMMAND}"
        "-DJW_SOURCE=${CMAKE_SOURCE_DIR}" "-DJW_BINARY=${CMAKE_BINARY_DIR}"
        "-DJW_RUN_ID=${JW_VERIFICATION_RUN_ID}" -P "${CMAKE_SOURCE_DIR}/tests/TestInstalledGameplay.cmake")
      set_tests_properties(jw_installed_gameplay PROPERTIES TIMEOUT 120
        FIXTURES_REQUIRED "jw_installed_package;jw_catch_image" FIXTURES_SETUP jw_installed_gameplay_report)
      add_test(NAME jw_installed_gameplay_controls COMMAND "${CMAKE_COMMAND}"
        "-DJW_SOURCE=${CMAKE_SOURCE_DIR}" "-DJW_BINARY=${CMAKE_BINARY_DIR}"
        "-DJW_RUN_ID=${JW_VERIFICATION_RUN_ID}" -P "${CMAKE_SOURCE_DIR}/tests/TestGameplayEvidence.cmake")
      set_tests_properties(jw_installed_gameplay_controls PROPERTIES TIMEOUT 120 FIXTURES_REQUIRED jw_installed_gameplay_report)
      set(JW_GAMEPLAY_INSTALLED_AVAILABLE ON)
      list(APPEND JW_GAMEPLAY_TESTS jw_installed_gameplay jw_installed_gameplay_controls)
      list(APPEND JW_REQUIRED_TESTS jw_installed_gameplay jw_installed_gameplay_controls)
    endif()
    add_test(NAME jw_installed_development_guest COMMAND "${CMAKE_COMMAND}"
      "-DJW_BINARY=${CMAKE_BINARY_DIR}" "-DJW_DEVELOPMENT_IMAGE=${CMAKE_BINARY_DIR}/development.jgd"
      "-DJW_DEVELOPMENT_REBUILD=${JW_REBUILD_DEVELOPMENT_GUEST}"
      "-DJW_CANONICAL_RUN_ID=${JW_VERIFICATION_RUN_ID}"
      "-DJW_TEST_GUEST=$<TARGET_FILE:jw-test-guest>"
      -DJW_DEVELOPMENT=ON -P "${CMAKE_SOURCE_DIR}/tests/TestInstalledConsumer.cmake")
    set_tests_properties(jw_installed_development_guest PROPERTIES TIMEOUT 30 FIXTURES_REQUIRED "jw_development_images;jw_installed_package" FIXTURES_SETUP jw_installed_development_report)
    add_test(NAME jw_installed_package_controls COMMAND "${CMAKE_COMMAND}"
      "-DJW_BINARY=${CMAKE_BINARY_DIR}" "-DJW_CONFIG=$<CONFIG>" "-DJW_COMPILER=${CMAKE_C_COMPILER}"
      -DJW_PACKAGE_CONTROLS=ON -P "${CMAKE_SOURCE_DIR}/tests/TestInstalledConsumer.cmake")
    set_tests_properties(jw_installed_package_controls PROPERTIES TIMEOUT 120 FIXTURES_REQUIRED jw_installed_package)
    add_test(NAME jw_installed_evidence_controls COMMAND "${CMAKE_COMMAND}"
      "-DJW_BINARY=${CMAKE_BINARY_DIR}" "-DJW_PROGRESS=$<TARGET_FILE:jw-test-progress>"
      -DJW_DEVELOPMENT_ONLY=ON
      -P "${CMAKE_SOURCE_DIR}/tests/TestInstalledEvidence.cmake")
    set_tests_properties(jw_installed_evidence_controls PROPERTIES TIMEOUT 45 FIXTURES_REQUIRED "jw_installed_package;jw_development_images;jw_installed_development_report")
    add_test(NAME jw_installed_baseline COMMAND "${CMAKE_COMMAND}"
      "-DJW_BINARY=${CMAKE_BINARY_DIR}" -DJW_BASELINE=ON -P "${CMAKE_SOURCE_DIR}/tests/TestInstalledConsumer.cmake")
    set_tests_properties(jw_installed_baseline PROPERTIES TIMEOUT 30 FIXTURES_REQUIRED jw_installed_package FIXTURES_SETUP jw_baseline_receipt)
    add_test(NAME jw_local_artifact COMMAND "${CMAKE_COMMAND}"
      "-DJW_BINARY=${CMAKE_BINARY_DIR}" "-DJW_CONFIG=$<CONFIG>" "-DJW_COMPILER=${CMAKE_C_COMPILER}"
      "-DJW_SANITIZERS=${JW_ENABLE_SANITIZERS}" "-DJW_CANONICAL_RUN_ID=${JW_VERIFICATION_RUN_ID}" -P "${CMAKE_SOURCE_DIR}/tests/TestLocalArtifact.cmake")
    set_tests_properties(jw_local_artifact PROPERTIES TIMEOUT 120 FIXTURES_REQUIRED "jw_installed_package;jw_baseline_receipt")
    set_tests_properties(jw_local_artifact PROPERTIES FIXTURES_SETUP jw_diagnostic_artifact)
    add_test(NAME jw_diagnostic_binding COMMAND "${CMAKE_COMMAND}" "-DJW_BINARY=${CMAKE_BINARY_DIR}" "-DJW_RUN_ID=${JW_VERIFICATION_RUN_ID}" -P "${CMAKE_SOURCE_DIR}/tests/TestDiagnosticBinding.cmake")
    set_tests_properties(jw_diagnostic_binding PROPERTIES TIMEOUT 30 FIXTURES_REQUIRED "jw_diagnostic_artifact;jw_installed_development_report")
  endif()
  add_executable(jw-test-unavailable-host tools/headless.c)
  target_compile_definitions(jw-test-unavailable-host PRIVATE JW_HOST_ADMISSION_UNAVAILABLE=1)
  target_link_libraries(jw-test-unavailable-host PRIVATE jaggywar)
  jw_c_target(jw-test-unavailable-host)
  if(WIN32)
    set(JW_UNAVAILABLE_HOST_CLI "$<TARGET_FILE:jaggywar-headless>")
  else()
    set(JW_UNAVAILABLE_HOST_CLI "$<TARGET_FILE:jw-test-unavailable-host>")
  endif()
  add_library(jaggywar-test STATIC src/machine.c src/cpu.c src/legality.c src/devices.c src/dsp.c src/tom_cry.c src/cry_color.c src/eeprom.c)
  target_include_directories(jaggywar-test PUBLIC include PRIVATE src)
  target_compile_definitions(jaggywar-test PRIVATE JW_TESTING=1)
  jw_c_target(jaggywar-test)
  # CPU corpus build: every aligned address is flat test memory. Never installed.
  add_library(jaggywar-flat STATIC src/machine.c src/cpu.c src/legality.c src/devices.c src/dsp.c src/tom_cry.c src/cry_color.c src/eeprom.c)
  target_include_directories(jaggywar-flat PUBLIC include PRIVATE src)
  target_compile_definitions(jaggywar-flat PRIVATE JW_TEST_FLAT_BUS=1)
  jw_c_target(jaggywar-flat)
  add_executable(jw-test-m68000 tests/test_m68000.c tests/opcode_classes.c)
  target_include_directories(jw-test-m68000 PRIVATE src)
  target_link_libraries(jw-test-m68000 PRIVATE jaggywar-flat)
  jw_c_target(jw-test-m68000)
  # Corpus slices in table order (tests/m68000_pins.h): each file name with the
  # SHA-256 of its committed bytes. Slices are additive and immutable.
  set(JW_CPU_SLICE_FILES m68000-slice.bin m68000-breadth-1.bin m68000-breadth-2.bin m68000-breadth-3.bin m68000-breadth-4.bin m68000-breadth-5.bin m68000-exceptions-1.bin m68000-movem.bin m68000-arith-ea.bin)
  set(JW_CPU_SLICE_DIGESTS
    ceed8abf62bb5d4cc68058e2145e1250d7f0f4f2efc6687a3154eb7032596d01
    64d4024b373e9c9cadeb1cb6b3d4009d88e908722cf6ef0fe86343cf449a83f7
    be98d72a41ccc2da89a7f4c114d0773b59c103999831512311b7252bc3f74e22
    cfd51263e8c9a0c6f3c25e1b4bdeb4dc7e8f9a80b5496f7ca142bc14e57a5e2e
    e05a932bc605e07dddc2bd48fa6ab0168a43def2dc1505d585fdd434b96fc82c
    2c46ac6a3d2e877962747845c3e2f8f095724620bdc4ac94978a7b3f5bf3cf56
    166a838cb731782a59e378f8469f2dc2a565439b45b80eaf8b2fa3733d4f2349
    919f8ed4c321a286d9302f9d85c034a00ffa2b671e3927c3485fc3395b11d909
    76eda3d483bdf70bc867be2cf2b26c82e651c54513494bcefa07825ad672e851)
  # Slices checked structurally but not replayed; a later plan lists a slice here
  # in the task that adds it and removes it in the task that lands its decoder.
  set(JW_CPU_STRUCTURE_ONLY_SLICES "")
  set(jw_slice_checks "")
  set(jw_slice_paths "")
  list(LENGTH JW_CPU_SLICE_FILES jw_slice_total)
  math(EXPR jw_slice_last "${jw_slice_total} - 1")
  foreach(index RANGE ${jw_slice_last})
    list(GET JW_CPU_SLICE_FILES ${index} jw_file)
    list(GET JW_CPU_SLICE_DIGESTS ${index} jw_digest)
    string(APPEND jw_slice_checks "file(SHA256 \"${CMAKE_SOURCE_DIR}/tests/data/${jw_file}\" digest)
if(NOT digest STREQUAL \"${jw_digest}\")
  message(FATAL_ERROR \"m68000 slice ${jw_file} digest differs: \${digest}\")
endif()
")
    string(APPEND jw_slice_paths " \"${CMAKE_SOURCE_DIR}/tests/data/${jw_file}\"")
  endforeach()
  set(jw_structure_args "")
  if(JW_CPU_STRUCTURE_ONLY_SLICES)
    string(REPLACE ";" "," jw_structure_list "${JW_CPU_STRUCTURE_ONLY_SLICES}")
    set(jw_structure_args " --structure-only ${jw_structure_list}")
  endif()
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/CpuCorpus.cmake" CONTENT "cmake_minimum_required(VERSION 3.20)
${jw_slice_checks}execute_process(COMMAND \"$<TARGET_FILE:jw-test-m68000>\"${jw_slice_paths}${jw_structure_args}
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 25)
message(\"\${output}\${error}\")
if(NOT result STREQUAL \"0\")
  message(FATAL_ERROR \"m68000 corpus comparison failed: \${result}\")
endif()
")
  add_test(NAME jw_cpu_corpus COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/CpuCorpus.cmake")
  set_tests_properties(jw_cpu_corpus PROPERTIES TIMEOUT 30)
  # Every control runs once per slice, aimed with --slice. --expect-wrong needs a
  # replayed slice, so it is omitted for a structure-only one; the rest are
  # walk-level and always run.
  set(jw_slice_control_calls "")
  foreach(index RANGE ${jw_slice_last})
    if(NOT index IN_LIST JW_CPU_STRUCTURE_ONLY_SLICES)
      string(APPEND jw_slice_control_calls "rejected(--expect-wrong wrong_expectation ${index})\n")
    endif()
    string(APPEND jw_slice_control_calls "rejected(--raise-floor below_floor ${index})
rejected(--truncate slice_malformed ${index})
rejected(--wrong-pair wrong_pair ${index})
rejected(--repeat-case repeated_case ${index})
rejected(--unused-case \"selected is not every usable case\" ${index})
rejected(--wrong-family \"unknown or repeated family\" ${index})
rejected(--misclassify class_mismatch ${index})
")
  endforeach()
  # The breadth form rows are matched by the pairs of slices 1 to 5 and the MOVEM
  # slice (7); the pairs of the exceptions slice are matched by the exception rows
  # in the breadth audit.
  set(jw_breadth_slice_last 5)
  # The profile 4 pass over the profile 2 slices has its own deliberately wrong expectation.
  string(APPEND jw_slice_control_calls "rejected(--p4-wrong-pass wrong_expectation 0)\n")
  set(jw_drop_form_calls "")
  if(jw_breadth_slice_last GREATER 0)
    foreach(index RANGE 1 ${jw_breadth_slice_last})
      string(APPEND jw_drop_form_calls "rejected(--drop-form form_mismatch ${index})\n")
    endforeach()
  endif()
  # The MOVEM slice also replays on profile 2 and its pairs are matched by breadth
  # form rows, so it gets the same --drop-form control. Slice 6 is profile 4 and is
  # not eligible. The arith-ea slice (index 8) also replays on profile 2 and every
  # pair is matched by a breadth form row, so it gets the same control.
  string(APPEND jw_drop_form_calls "rejected(--drop-form form_mismatch 7)\n")
  string(APPEND jw_drop_form_calls "rejected(--drop-form form_mismatch 8)\n")
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/CpuCorpusControls.cmake" CONTENT "cmake_minimum_required(VERSION 3.20)
# One control on one slice: the optional third argument aims it with --slice.
function(rejected flag marker)
  set(aim \"\")
  set(tag \"\")
  if(DEFINED ARGV2)
    set(aim --slice \${ARGV2})
    set(tag \"-slice\${ARGV2}\")
  endif()
  execute_process(COMMAND \"$<TARGET_FILE:jw-test-m68000>\"${jw_slice_paths}${jw_structure_args} \${flag} \${aim}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 15)
  file(WRITE \"$<TARGET_FILE_DIR:jw-test-m68000>/corpus\${flag}\${tag}.log\" \"exit=\${result}\\n\${output}\${error}\")
  if(NOT result STREQUAL \"1\" OR NOT error MATCHES \"\${marker}\")
    message(FATAL_ERROR \"Corpus control \${flag} \${aim} was not rejected for \${marker}: \${result}: \${output}\${error}\")
  endif()
endfunction()
${jw_slice_control_calls}${jw_drop_form_calls}function(pairs_rejected flag marker)
  execute_process(COMMAND \"$<TARGET_FILE:jw-test-cpu-pairs>\" \${flag}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 15)
  if(NOT result STREQUAL \"1\" OR NOT error MATCHES \"\${marker}\")
    message(FATAL_ERROR \"Pair control \${flag} was not rejected for \${marker}: \${result}: \${output}\${error}\")
  endif()
endfunction()
pairs_rejected(--expect-wrong wrong_expectation)
pairs_rejected(--drop-pair pair_uncovered)
pairs_rejected(--drop-extra extra_uncovered)
function(breadth_rejected flag marker)
  execute_process(COMMAND \"$<TARGET_FILE:jw-test-cpu-breadth>\" \${flag}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 15)
  if(NOT result STREQUAL \"1\" OR NOT error MATCHES \"\${marker}\")
    message(FATAL_ERROR \"Breadth control \${flag} was not rejected for \${marker}: \${result}: \${output}\${error}\")
  endif()
endfunction()
breadth_rejected(--expect-wrong wrong_expectation)
breadth_rejected(--wrong-form wrong_expectation)
breadth_rejected(--wrong-divs wrong_expectation)
breadth_rejected(--wrong-tas wrong_expectation)
breadth_rejected(--wrong-shift wrong_expectation)
breadth_rejected(--wrong-immediate-ea wrong_expectation)
breadth_rejected(--wrong-jsr-pc wrong_expectation)
breadth_rejected(--wrong-cmpw wrong_expectation)
breadth_rejected(--wrong-movem-d16 wrong_expectation)
breadth_rejected(--wrong-movem-store wrong_expectation)
breadth_rejected(--wrong-bcc-word wrong_expectation)
breadth_rejected(--wrong-move-post-disp wrong_expectation)
breadth_rejected(--wrong-add-post wrong_expectation)
breadth_rejected(--wrong-subb-d16 wrong_expectation)
breadth_rejected(--wrong-add-ea wrong_expectation)
breadth_rejected(--wrong-sub-ea wrong_expectation)
breadth_rejected(--wrong-subi wrong_expectation)
breadth_rejected(--wrong-move-post-absl wrong_expectation)
breadth_rejected(--wrong-move-word-pre wrong_expectation)
breadth_rejected(--partial-commit not_atomic)
breadth_rejected(--drop-form form_uncovered)
")
  add_test(NAME jw_cpu_corpus_controls COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/CpuCorpusControls.cmake")
  set_tests_properties(jw_cpu_corpus_controls PROPERTIES TIMEOUT 60)
  add_executable(jw-test-machine tests/test_machine.c)
  target_include_directories(jw-test-machine PRIVATE src)
  target_link_libraries(jw-test-machine PRIVATE jaggywar-test)
  jw_c_target(jw-test-machine)
  add_test(NAME jw_profile_lifecycle COMMAND jw-test-machine)
  add_test(NAME jw_cli_profile COMMAND jaggywar-headless profile --profile 1)
  set_tests_properties(jw_profile_lifecycle jw_cli_profile PROPERTIES TIMEOUT 10)
  set_tests_properties(jw_cli_profile PROPERTIES PASS_REGULAR_EXPRESSION "\"profile_id\":1,\"name\":\"jaggywar-diagnostic-ntsc\".*\"execution\":true")
  set(av_fixture_script [==[
cmake_minimum_required(VERSION 3.20)
set(dir "@CMAKE_BINARY_DIR@")
set(encoder "$<TARGET_FILE:jaggywar-av-diagnostic>")
set(native "$<TARGET_FILE:jw-test-av>")
function(ok)
  execute_process(COMMAND ${ARGV} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 5)
  if(NOT result STREQUAL "0")
    message(FATAL_ERROR "A/V fixture subprocess failed: ${result}: ${output}${error}")
  endif()
endfunction()
ok("${encoder}" --self-test)
ok("${encoder}" "${dir}/av-a.jgd")
ok("${encoder}" "${dir}/av-b.jgd")
ok("${encoder}" "${dir}/av-changed.jgd" 1)
ok("${encoder}" "${dir}/av-fault.jgd" fault)
file(SHA256 "${dir}/av-a.jgd" a)
file(SHA256 "${dir}/av-b.jgd" b)
file(SHA256 "${dir}/av-changed.jgd" changed)
file(SHA256 "${dir}/av-fault.jgd" fault)
if(NOT a STREQUAL b OR a STREQUAL changed)
  message(FATAL_ERROR "Original A/V rebuild/guest perturbation was not meaningful")
endif()
ok("@CMAKE_COMMAND@" -E compare_files "${dir}/av-a.jgd" "${dir}/av-b.jgd")
file(READ "${dir}/av-a.jgd" hex HEX)
string(SUBSTRING "${hex}" 0 64 header)
if(NOT header STREQUAL "4a47443100010020000000010000100000001200002000000000031a00000000" OR
   NOT hex MATCHES "23fc1100000000f00020" OR NOT hex MATCHES "23fc0000000c00001114")
  message(FATAL_ERROR "Independent A/V header/OLP/stop encoding samples disagree")
endif()
foreach(pressed IN ITEMS 0 1)
  ok("${native}" --fixture "${dir}/av-a.jgd" "${pressed}" 0)
  ok("${native}" --fixture "${dir}/av-changed.jgd" "${pressed}" 1)
endforeach()
execute_process(COMMAND "${native}" --fixture "${dir}/av-a.jgd" 0 1 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 5)
file(WRITE "${dir}/av-wrong-native-expectation.log" "exit=${result}\n${output}${error}")
if(NOT result STREQUAL "1" OR NOT error MATCHES "expected_pixels")
  message(FATAL_ERROR "Wrong expected guest pixels did not fail semantically")
endif()
foreach(bad IN ITEMS 2 -1 +1 1x 99999999999)
  execute_process(COMMAND "${encoder}" "${dir}/av-invalid.jgd" "${bad}" RESULT_VARIABLE result TIMEOUT 5)
  if(NOT result STREQUAL "2")
    message(FATAL_ERROR "A/V encoder accepted malformed variant ${bad}")
  endif()
endforeach()
file(SHA256 "@CMAKE_SOURCE_DIR@/fixtures/av.c" source)
file(SIZE "${dir}/av-a.jgd" size)
file(WRITE "${dir}/av-manifest.txt" "source_sha256=${source}\nimage_sha256=${a}\nchanged_image_sha256=${changed}\nfault_image_sha256=${fault}\nimage_bytes=${size}\ncompiler=@CMAKE_C_COMPILER_ID@ @CMAKE_C_COMPILER_VERSION@\ncmake=@CMAKE_VERSION@\nprofile=1 JGD1 direct-load entry1200\nsource=original project emitter/program\nembedded_assets=original bitmap/palette literal data; imports=none\nnotices=none; local_use=requested project testing; distribution_license=pending\n")
]==])
  string(CONFIGURE "${av_fixture_script}" av_fixture_configured @ONLY)
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/AvFixture.cmake" CONTENT "${av_fixture_configured}")
  set(av_capture_script [==[
cmake_minimum_required(VERSION 3.20)
set(dir "@CMAKE_BINARY_DIR@")
set(cli "$<TARGET_FILE:jaggywar-headless>")
function(value report key type wanted)
  string(JSON actual_type ERROR_VARIABLE error TYPE "${report}" "${key}")
  if(error OR NOT actual_type STREQUAL "${type}")
    message(FATAL_ERROR "AV evidence invalid/missing type ${key}: ${error}")
  endif()
  string(JSON actual GET "${report}" "${key}")
  if(NOT actual STREQUAL "${wanted}")
    message(FATAL_ERROR "AV evidence wrong ${key}: ${actual}, wanted ${wanted}")
  endif()
endfunction()
function(array report key expected)
  string(JSON type ERROR_VARIABLE error TYPE "${report}" "${key}")
  if(error OR NOT type STREQUAL ARRAY)
    message(FATAL_ERROR "AV evidence missing array ${key}")
  endif()
  string(JSON count LENGTH "${report}" "${key}")
  list(LENGTH expected wanted)
  if(NOT count EQUAL wanted OR count EQUAL 0)
    message(FATAL_ERROR "AV evidence wrong/empty ${key} count")
  endif()
  math(EXPR last "${count}-1")
  foreach(i RANGE 0 ${last})
    string(JSON type TYPE "${report}" "${key}" ${i})
    string(JSON actual GET "${report}" "${key}" ${i})
    list(GET expected ${i} wanted_value)
    if(NOT type STREQUAL NUMBER OR NOT actual STREQUAL "${wanted_value}")
      message(FATAL_ERROR "AV evidence wrong ${key}[${i}]: ${actual}, wanted ${wanted_value}")
    endif()
  endforeach()
endfunction()
function(check result report pressed variant)
  if(NOT result STREQUAL "0")
    message(FATAL_ERROR "AV evidence process failed: ${result}")
  endif()
  value("${report}" status STRING ok)
  value("${report}" stop_reason STRING budget)
  foreach(key IN ITEMS admitted executed bounded_capture video_valid audio_valid)
    value("${report}" "${key}" BOOLEAN ON)
  endforeach()
  foreach(key IN ITEMS completed video_interlaced audio_cadence_varies expectation_checked expectation_match)
    value("${report}" "${key}" BOOLEAN OFF)
  endforeach()
  foreach(pair IN ITEMS actual_steps:120 retired_instructions:30 interrupt_entries:0 idle_ticks:90 virtual_ticks:120 total_steps:120 fault:0 pc:4890 sp:2097152 sr:9984 pad1:0 video_fields:1 audio_pairs:1 video_format:1 video_width:16 video_height:2 video_stride:16 video_field_index:0 audio_format:1 audio_frames:1 audio_channels:2 audio_sample_rate:48000 audio_rate_numerator:48000 audio_rate_denominator:1 audio_ticks_per_frame:64)
    string(REPLACE ":" ";" parts "${pair}")
    list(GET parts 0 key)
    list(GET parts 1 wanted)
    value("${report}" "${key}" NUMBER "${wanted}")
  endforeach()
  if(pressed)
    value("${report}" pad0 NUMBER 16)
  else()
    value("${report}" pad0 NUMBER 0)
  endif()
  set(pixels 0 0 16711680 65280 255 16777215 16776960 16711935 65535 0 0 0 0 0 0 0
    0 0 0 65535 16711935 16776960 16777215 255 65280 16711680 0 0 0 0 0 0)
  if(pressed)
    list(REMOVE_AT pixels 25)
    list(INSERT pixels 25 255)
    list(REMOVE_AT pixels 2)
    list(INSERT pixels 2 255)
    set(left 8192)
    set(right -24576)
    if(variant)
      set(left 4096)
    endif()
  else()
    set(left 16384)
    set(right -16384)
    if(variant)
      set(left 12288)
    endif()
  endif()
  if(variant)
    list(REMOVE_AT pixels 24)
    list(INSERT pixels 24 65535)
    list(REMOVE_AT pixels 3)
    list(INSERT pixels 3 65535)
  endif()
  array("${report}" pixels "${pixels}")
  array("${report}" samples "${left};${right}")
  array("${report}" audio_frame_periods 64)
endfunction()
if(DEFINED JW_AV_RECEIPT)
  file(READ "${JW_AV_RECEIPT}" report)
  check("${JW_PROCESS_RESULT}" "${report}" "${JW_PRESSED}" "${JW_VARIANT}")
  return()
endif()
function(capture file pressed)
  set(steps 120)
  if(ARGC GREATER 2)
    set(steps "${ARGV2}")
  endif()
  if(pressed)
    set(mask 16)
  else()
    set(mask 0)
  endif()
  execute_process(COMMAND "${cli}" capture --profile 1 --content "${file}" --steps "${steps}" --pad0 "${mask}" --pad1 0
    RESULT_VARIABLE result OUTPUT_VARIABLE report ERROR_VARIABLE error TIMEOUT 5)
  set(last_report "${report}" PARENT_SCOPE)
  set(last_result "${result}" PARENT_SCOPE)
endfunction()
if(NOT JW_AV_NEGATIVE)
  foreach(variant IN ITEMS 0 1)
    if(variant)
      set(path "${dir}/av-changed.jgd")
    else()
      set(path "${dir}/av-a.jgd")
    endif()
    foreach(pressed IN ITEMS 0 1)
      capture("${path}" "${pressed}")
      check("${last_result}" "${last_report}" "${pressed}" "${variant}")
    endforeach()
  endforeach()
  return()
endif()
set(logdir "${dir}/av-evidence")
file(MAKE_DIRECTORY "${logdir}")
capture("${dir}/av-a.jgd" 0)
check("${last_result}" "${last_report}" 0 0)
set(positive "${last_report}")
function(probe name result report)
  set(path "${logdir}/${name}.output")
  file(WRITE "${path}" "${report}")
  file(WRITE "${logdir}/${name}.process-result" "${result}\n")
  execute_process(COMMAND "${CMAKE_COMMAND}" "-DJW_AV_RECEIPT=${path}" "-DJW_PROCESS_RESULT=${result}" -DJW_PRESSED=0 -DJW_VARIANT=0
    -P "${CMAKE_CURRENT_LIST_FILE}" RESULT_VARIABLE checked OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 5)
  file(WRITE "${logdir}/${name}.check.log" "exit=${checked}\n${output}${error}")
  if(NOT checked STREQUAL "1" OR NOT error MATCHES "AV evidence")
    message(FATAL_ERROR "AV evidence checker failed to reject ${name}: ${checked}: ${output}${error}")
  endif()
endfunction()
probe(missing 0 "")
probe(malformed 0 "{")
string(JSON changed REMOVE "${positive}" video_valid)
probe(missing-field 0 "${changed}")
string(JSON changed SET "${positive}" video_width "\"16\"")
probe(wrong-type 0 "${changed}")
string(JSON changed SET "${positive}" pixels 2 0)
probe(wrong-pixel 0 "${changed}")
set(changed "${positive}")
foreach(i RANGE 0 31)
  string(JSON changed SET "${changed}" pixels ${i} 0)
endforeach()
probe(constant-field 0 "${changed}")
string(JSON changed SET "${positive}" pixels "[]")
probe(absent-video 0 "${changed}")
string(JSON changed SET "${positive}" samples "[]")
probe(absent-audio 0 "${changed}")
string(JSON changed SET "${positive}" samples "[-16384,16384]")
probe(swapped-channels 0 "${changed}")
string(JSON changed SET "${positive}" samples "[1,1]")
probe(constant-samples 0 "${changed}")
foreach(pair IN ITEMS audio_frames:2 audio_sample_rate:44100 audio_format:2 audio_ticks_per_frame:128)
  string(REPLACE ":" ";" parts "${pair}")
  list(GET parts 0 key)
  list(GET parts 1 bad)
  string(JSON changed SET "${positive}" "${key}" "${bad}")
  probe("wrong-${key}" 0 "${changed}")
endforeach()
string(JSON changed SET "${positive}" completed true)
probe(false-completion 0 "${changed}")
string(JSON changed SET "${positive}" status "\"guest_fault\"")
probe(false-status 0 "${changed}")
foreach(steps IN ITEMS 0 10 91 1000001)
  execute_process(COMMAND "${cli}" capture --profile 1 --content "${dir}/av-a.jgd" --steps "${steps}" --pad0 0 --pad1 0
    RESULT_VARIABLE result OUTPUT_VARIABLE report ERROR_VARIABLE error TIMEOUT 5)
  probe("actual-incomplete-${steps}" "${result}" "${report}")
endforeach()
execute_process(COMMAND "${cli}" capture --profile 1 --content "${dir}/av-a.jgd" --steps 120 --pad0 2097152 --pad1 0
  RESULT_VARIABLE result OUTPUT_VARIABLE report ERROR_VARIABLE error TIMEOUT 5)
probe(actual-invalid-input "${result}" "${report}")
execute_process(COMMAND "$<TARGET_FILE:jw-test-machine>" --write-fixture "${logdir}/fault.jgd" RESULT_VARIABLE created TIMEOUT 5)
if(NOT created STREQUAL "0")
  message(FATAL_ERROR "AV evidence fault-fixture creation failed")
endif()
capture("${logdir}/fault.jgd" 0)
probe(actual-guest-fault "${last_result}" "${last_report}")
capture("${dir}/av-fault.jgd" 0 200)
if(NOT last_result STREQUAL "7")
  message(FATAL_ERROR "AV evidence late device fault did not reach native failure")
endif()
value("${last_report}" video_valid BOOLEAN ON)
value("${last_report}" audio_valid BOOLEAN ON)
value("${last_report}" fault NUMBER 4)
probe(actual-partial-device-fault "${last_result}" "${last_report}")
file(WRITE "${logdir}/harness.cmake" "message(FATAL_ERROR \"deliberate harness failure\")\n")
execute_process(COMMAND "${CMAKE_COMMAND}" -P "${logdir}/harness.cmake" RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 5)
file(WRITE "${logdir}/harness-process.log" "${output}${error}")
if(NOT result STREQUAL "1")
  message(FATAL_ERROR "AV evidence harness control did not fail")
endif()
probe(actual-harness "${result}" "${positive}")
execute_process(COMMAND "$<TARGET_FILE:jw-test-progress>" --abort RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 10)
file(WRITE "${logdir}/crash-process.log" "${output}${error}")
if(result MATCHES "^[0-9]+$" OR result MATCHES "timeout")
  message(FATAL_ERROR "AV evidence crash control did not crash: ${result}")
endif()
probe(actual-crash "${result}" "${positive}")
execute_process(COMMAND "$<TARGET_FILE:jw-test-progress>" --wait RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 1)
file(WRITE "${logdir}/timeout-process.log" "${output}${error}")
if(NOT result MATCHES "timeout")
  message(FATAL_ERROR "AV evidence timeout control did not time out: ${result}")
endif()
probe(actual-timeout "${result}" "${positive}")
]==])
  string(CONFIGURE "${av_capture_script}" av_capture_configured @ONLY)
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/AvCapture.cmake" CONTENT "${av_capture_configured}")
  add_test(NAME jw_av_fixture_rebuild COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/AvFixture.cmake")
  set_tests_properties(jw_av_fixture_rebuild PROPERTIES TIMEOUT 20 FIXTURES_SETUP jw_av_images)
  if(JW_HOST_FILE_ROUTE_AVAILABLE)
    add_test(NAME jw_av_capture COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/AvCapture.cmake")
    add_test(NAME jw_av_evidence_controls COMMAND "${CMAKE_COMMAND}" -DJW_AV_NEGATIVE=ON -P "${CMAKE_BINARY_DIR}/AvCapture.cmake")
    set_tests_properties(jw_av_capture PROPERTIES TIMEOUT 15 FIXTURES_REQUIRED jw_av_images)
    set_tests_properties(jw_av_evidence_controls PROPERTIES TIMEOUT 20 FIXTURES_REQUIRED jw_av_images)
  endif()
  add_executable(jw-test-av tests/test_av.c)
  target_include_directories(jw-test-av PRIVATE src)
  target_link_libraries(jw-test-av PRIVATE jaggywar-test)
  jw_c_target(jw-test-av)
  add_test(NAME jw_audio_transport COMMAND jw-test-av)
  set_tests_properties(jw_audio_transport PROPERTIES TIMEOUT 15)
  add_executable(jw-test-video tests/test_video.c)
  target_include_directories(jw-test-video PRIVATE src)
  target_link_libraries(jw-test-video PRIVATE jaggywar-test)
  jw_c_target(jw-test-video)
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/VideoNegative.cmake" CONTENT [=[
cmake_minimum_required(VERSION 3.20)
execute_process(COMMAND "$<TARGET_FILE:jw-test-video>" --expect-wrong RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 5)
file(WRITE "$<TARGET_FILE_DIR:jw-test-video>/video-wrong-expectation.log" "exit=${result}\n${output}${error}")
if(NOT result STREQUAL "1" OR NOT error MATCHES "wrong_pixels")
  message(FATAL_ERROR "Wrong/constant field expectation was not rejected semantically: ${result}: ${output}${error}")
endif()
]=])
  add_test(NAME jw_video_expectation_controls COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/VideoNegative.cmake")
  set_tests_properties(jw_video_expectation_controls PROPERTIES TIMEOUT 10)
  add_test(NAME jw_video_fields COMMAND jw-test-video)
  add_test(NAME jw_video_boundaries COMMAND jw-test-video boundaries)
  set_tests_properties(jw_video_fields jw_video_boundaries PROPERTIES TIMEOUT 10)
  add_executable(jw-test-input tests/test_input.c)
  target_include_directories(jw-test-input PRIVATE src)
  target_link_libraries(jw-test-input PRIVATE jaggywar-test)
  jw_c_target(jw-test-input)
  add_test(NAME jw_input_matrix COMMAND jw-test-input)
  set_tests_properties(jw_input_matrix PROPERTIES TIMEOUT 10)
  add_executable(jw-test-progress tests/test_progress.c)
  target_link_libraries(jw-test-progress PRIVATE jaggywar)
  jw_c_target(jw-test-progress)
  add_test(NAME jw_loaded_replay COMMAND jw-test-progress "${CMAKE_BINARY_DIR}/timer.jgd" "${CMAKE_BINARY_DIR}/timer-changed.jgd")
  set_tests_properties(jw_loaded_replay PROPERTIES TIMEOUT 10 FIXTURES_REQUIRED jw_diagnostic)
  add_executable(jw-test-tom tests/test_tom.c)
  target_include_directories(jw-test-tom PRIVATE src)
  target_link_libraries(jw-test-tom PRIVATE jaggywar-test)
  jw_c_target(jw-test-tom)
  add_test(NAME jw_tom_boundaries COMMAND jw-test-tom --boundaries)
  set_tests_properties(jw_tom_boundaries PROPERTIES TIMEOUT 10)
  # The WAV checker carries the hand-derived 40-frame expectation and the three
  # mutation controls; the test registration follows with the file-route gate.
  add_executable(jw-test-wav tests/test_wav.c)
  target_include_directories(jw-test-wav PRIVATE tests)
  jw_c_target(jw-test-wav)
  add_executable(jw-test-dsp tests/test_dsp.c)
  target_include_directories(jw-test-dsp PRIVATE src)
  target_link_libraries(jw-test-dsp PRIVATE jaggywar)
  jw_c_target(jw-test-dsp)
  add_test(NAME jw_dsp COMMAND jw-test-dsp)
  set_tests_properties(jw_dsp PROPERTIES TIMEOUT 30)
  list(APPEND JW_REQUIRED_TESTS jw_dsp)
  # Each control runs a DSP check against a wrong expectation or a wrong
  # instruction word and must exit 1 with its marker.
  set(JW_DSP_CONTROL_SCRIPT "cmake_minimum_required(VERSION 3.20)\n")
  foreach(control IN ITEMS "--expect-wrong-result|result" "--expect-wrong-fault|fault" "--wrong-word|word"
      "--expect-wrong-transmit-overwrite|transmit-overwrite"
      "--expect-wrong-pcm-shift|pcm-shift" "--expect-wrong-pcm-swap|pcm-swap"
      "--expect-wrong-pcm-offset|pcm-offset" "--expect-wrong-full-state|full-state"
      "--expect-wrong-end-while-running|end-while-running")
    string(REPLACE "|" ";" control_parts "${control}")
    list(GET control_parts 0 control_mode)
    list(GET control_parts 1 control_marker)
    string(APPEND JW_DSP_CONTROL_SCRIPT "execute_process(COMMAND \"$<TARGET_FILE:jw-test-dsp>\" ${control_mode}
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 30)
if(NOT result STREQUAL \"1\" OR NOT error MATCHES \"wrong_expectation: ${control_marker}\")
  message(FATAL_ERROR \"Control ${control_mode} was not rejected: \${result}: \${output}\${error}\")
endif()
")
  endforeach()
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/DspControls.cmake" CONTENT "${JW_DSP_CONTROL_SCRIPT}")
  add_test(NAME jw_dsp_controls COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/DspControls.cmake")
  set_tests_properties(jw_dsp_controls PROPERTIES TIMEOUT 30)
  list(APPEND JW_REQUIRED_TESTS jw_dsp_controls)
  # The profile-5 GPU end-to-end route through the public API.
  add_executable(jw-test-gpu tests/test_gpu.c)
  target_include_directories(jw-test-gpu PRIVATE src)
  target_link_libraries(jw-test-gpu PRIVATE jaggywar)
  jw_c_target(jw-test-gpu)
  add_test(NAME jw_gpu COMMAND jw-test-gpu)
  set_tests_properties(jw_gpu PROPERTIES TIMEOUT 30)
  list(APPEND JW_REQUIRED_TESTS jw_gpu)
  # Each control runs a GPU check against a wrong expectation and must exit 1
  # with its marker.
  set(JW_GPU_CONTROL_SCRIPT "cmake_minimum_required(VERSION 3.20)\n")
  foreach(control IN ITEMS "--expect-wrong-result|result" "--expect-wrong-start-policy|start-policy"
      "--expect-wrong-fault|fault" "--expect-wrong-half-order|half-order"
      "--expect-wrong-order|order" "--expect-wrong-isolation|isolation"
      "--expect-wrong-ctrl-refusal|ctrl-accept" "--expect-wrong-ctrl-read-back|ctrl-read-back"
      "--expect-wrong-go-split|go-split" "--expect-wrong-single-go|single-go"
      "--expect-wrong-ctrl-running-zero|ctrl-running-zero")
    string(REPLACE "|" ";" control_parts "${control}")
    list(GET control_parts 0 control_mode)
    list(GET control_parts 1 control_marker)
    string(APPEND JW_GPU_CONTROL_SCRIPT "execute_process(COMMAND \"$<TARGET_FILE:jw-test-gpu>\" ${control_mode}
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 30)
if(NOT result STREQUAL \"1\" OR NOT error MATCHES \"wrong_expectation: ${control_marker}\")
  message(FATAL_ERROR \"Control ${control_mode} was not rejected: \${result}: \${output}\${error}\")
endif()
")
  endforeach()
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/GpuControls.cmake" CONTENT "${JW_GPU_CONTROL_SCRIPT}")
  add_test(NAME jw_gpu_controls COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/GpuControls.cmake")
  set_tests_properties(jw_gpu_controls PROPERTIES TIMEOUT 30)
  list(APPEND JW_REQUIRED_TESTS jw_gpu_controls)
  # The GPU instruction subset: literal-word rows for the 32 shared opcodes and
  # the exhaustive 64-opcode fault sweep.
  add_executable(jw-test-gpu-ops tests/test_gpu_ops.c)
  target_include_directories(jw-test-gpu-ops PRIVATE src)
  target_link_libraries(jw-test-gpu-ops PRIVATE jaggywar)
  jw_c_target(jw-test-gpu-ops)
  add_test(NAME jw_gpu_ops COMMAND jw-test-gpu-ops)
  set_tests_properties(jw_gpu_ops PROPERTIES TIMEOUT 30)
  list(APPEND JW_REQUIRED_TESTS jw_gpu_ops)
  # Each control runs a GPU-subset check against a wrong expectation and must
  # exit 1 with its marker.
  set(JW_GPU_OPS_CONTROL_SCRIPT "cmake_minimum_required(VERSION 3.20)\n")
  foreach(control IN ITEMS "--expect-wrong-result|result" "--wrong-word|word"
      "--wrong-subqt|subqt" "--wrong-shrq|shrq" "--wrong-addqt|addqt"
      "--wrong-btst|btst" "--wrong-xor|xor" "--wrong-moveta|moveta"
      "--wrong-loadb|loadb" "--wrong-shlq|shlq" "--wrong-or|or"
      "--wrong-movefa|movefa" "--wrong-and|and" "--wrong-sh|sh"
      "--wrong-rorq|rorq" "--wrong-neg|neg" "--wrong-addc|addc"
      "--wrong-not|not" "--wrong-storeb|storeb"
      "--expect-wrong-fault|fault" "--expect-wrong-subset|subset"
      "--expect-wrong-delay-slot|delay-slot" "--expect-wrong-jump|jump")
    string(REPLACE "|" ";" control_parts "${control}")
    list(GET control_parts 0 control_mode)
    list(GET control_parts 1 control_marker)
    string(APPEND JW_GPU_OPS_CONTROL_SCRIPT "execute_process(COMMAND \"$<TARGET_FILE:jw-test-gpu-ops>\" ${control_mode}
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 30)
if(NOT result STREQUAL \"1\" OR NOT error MATCHES \"wrong_expectation: ${control_marker}\")
  message(FATAL_ERROR \"Control ${control_mode} was not rejected: \${result}: \${output}\${error}\")
endif()
")
  endforeach()
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/GpuOpsControls.cmake" CONTENT "${JW_GPU_OPS_CONTROL_SCRIPT}")
  add_test(NAME jw_gpu_ops_controls COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/GpuOpsControls.cmake")
  set_tests_properties(jw_gpu_ops_controls PROPERTIES TIMEOUT 30)
  list(APPEND JW_REQUIRED_TESTS jw_gpu_ops_controls)
  # Literal-word instruction vectors, with their own controls.
  add_executable(jw-test-dsp-ops tests/test_dsp_ops.c)
  target_include_directories(jw-test-dsp-ops PRIVATE src)
  target_link_libraries(jw-test-dsp-ops PRIVATE jaggywar)
  jw_c_target(jw-test-dsp-ops)
  add_test(NAME jw_dsp_ops COMMAND jw-test-dsp-ops)
  set_tests_properties(jw_dsp_ops PROPERTIES TIMEOUT 30)
  list(APPEND JW_REQUIRED_TESTS jw_dsp_ops)
  set(JW_DSP_OPS_CONTROL_SCRIPT "cmake_minimum_required(VERSION 3.20)\n")
  foreach(control IN ITEMS "--expect-wrong-result|result" "--wrong-word|word" "--wrong-low-bits|low-bits")
    string(REPLACE "|" ";" control_parts "${control}")
    list(GET control_parts 0 control_mode)
    list(GET control_parts 1 control_marker)
    string(APPEND JW_DSP_OPS_CONTROL_SCRIPT "execute_process(COMMAND \"$<TARGET_FILE:jw-test-dsp-ops>\" ${control_mode}
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 30)
if(NOT result STREQUAL \"1\" OR NOT error MATCHES \"wrong_expectation: ${control_marker}\")
  message(FATAL_ERROR \"Control ${control_mode} was not rejected: \${result}: \${output}\${error}\")
endif()
")
  endforeach()
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/DspOpsControls.cmake" CONTENT "${JW_DSP_OPS_CONTROL_SCRIPT}")
  add_test(NAME jw_dsp_ops_controls COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/DspOpsControls.cmake")
  set_tests_properties(jw_dsp_ops_controls PROPERTIES TIMEOUT 30)
  list(APPEND JW_REQUIRED_TESTS jw_dsp_ops_controls)
  # The libretro message policy: the two fixed strings, the once-only predicate
  # and the extended-versus-legacy choice, proven on every host without the
  # Linux-only core module. The helper is header-only, so nothing is linked.
  add_executable(jw-test-libretro-message tests/test_libretro_message.c)
  target_include_directories(jw-test-libretro-message PRIVATE src/libretro)
  jw_c_target(jw-test-libretro-message)
  add_test(NAME jw_libretro_message COMMAND jw-test-libretro-message)
  set_tests_properties(jw_libretro_message PROPERTIES TIMEOUT 30)
  list(APPEND JW_REQUIRED_TESTS jw_libretro_message)
  set(JW_LIBRETRO_MESSAGE_CONTROL_SCRIPT "cmake_minimum_required(VERSION 3.20)\n")
  foreach(control IN ITEMS "--wrong-refusal-text|refusal-text" "--wrong-duplicate|duplicate"
      "--wrong-fallback|fallback" "--wrong-em-dash|em-dash")
    string(REPLACE "|" ";" control_parts "${control}")
    list(GET control_parts 0 control_mode)
    list(GET control_parts 1 control_marker)
    string(APPEND JW_LIBRETRO_MESSAGE_CONTROL_SCRIPT "execute_process(COMMAND \"$<TARGET_FILE:jw-test-libretro-message>\" ${control_mode}
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 30)
if(NOT result STREQUAL \"1\" OR NOT error MATCHES \"wrong_expectation: ${control_marker}\")
  message(FATAL_ERROR \"Control ${control_mode} was not rejected: \${result}: \${output}\${error}\")
endif()
")
  endforeach()
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/LibretroMessageControls.cmake" CONTENT "${JW_LIBRETRO_MESSAGE_CONTROL_SCRIPT}")
  add_test(NAME jw_libretro_message_controls COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/LibretroMessageControls.cmake")
  set_tests_properties(jw_libretro_message_controls PROPERTIES TIMEOUT 30)
  list(APPEND JW_REQUIRED_TESTS jw_libretro_message_controls)
  # The shared RISC seam: one opcode on both instances, the GPU RAM boundary and
  # the reset contract, through the internal step.
  add_executable(jw-test-risc-seam tests/test_risc_seam.c)
  target_include_directories(jw-test-risc-seam PRIVATE src)
  target_link_libraries(jw-test-risc-seam PRIVATE jaggywar)
  jw_c_target(jw-test-risc-seam)
  add_test(NAME jw_risc_seam COMMAND jw-test-risc-seam)
  set_tests_properties(jw_risc_seam PROPERTIES TIMEOUT 30)
  list(APPEND JW_REQUIRED_TESTS jw_risc_seam)
  # Each control runs a seam check against a wrong expectation and must exit 1
  # with its marker.
  set(JW_RISC_SEAM_CONTROL_SCRIPT "cmake_minimum_required(VERSION 3.20)\n")
  foreach(control IN ITEMS "--expect-same-name|same-name" "--expect-gpu-executes|gpu-executes"
      "--expect-dsp-executes-62|dsp-executes-62" "--expect-gpu-inherits|gpu-inherits"
      "--wrong-shared-row|shared-row")
    string(REPLACE "|" ";" control_parts "${control}")
    list(GET control_parts 0 control_mode)
    list(GET control_parts 1 control_marker)
    string(APPEND JW_RISC_SEAM_CONTROL_SCRIPT "execute_process(COMMAND \"$<TARGET_FILE:jw-test-risc-seam>\" ${control_mode}
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 30)
if(NOT result STREQUAL \"1\" OR NOT error MATCHES \"wrong_expectation: ${control_marker}\")
  message(FATAL_ERROR \"Control ${control_mode} was not rejected: \${result}: \${output}\${error}\")
endif()
")
  endforeach()
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/RiscSeamControls.cmake" CONTENT "${JW_RISC_SEAM_CONTROL_SCRIPT}")
  add_test(NAME jw_risc_seam_controls COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/RiscSeamControls.cmake")
  set_tests_properties(jw_risc_seam_controls PROPERTIES TIMEOUT 30)
  list(APPEND JW_REQUIRED_TESTS jw_risc_seam_controls)
  add_executable(jw-test-tom-cry tests/test_tom_cry.c)
  target_include_directories(jw-test-tom-cry PRIVATE src)
  target_link_libraries(jw-test-tom-cry PRIVATE jaggywar)
  jw_c_target(jw-test-tom-cry)
  add_test(NAME jw_tom_cry COMMAND jw-test-tom-cry)
  set_tests_properties(jw_tom_cry PROPERTIES TIMEOUT 10)
  list(APPEND JW_REQUIRED_TESTS jw_tom_cry)
  # Each control runs the serial clock anchors against a wrong expectation and
  # must exit 1 with its marker.
  set(JW_AUDIO_CLOCK_CONTROL_SCRIPT "cmake_minimum_required(VERSION 3.20)\n")
  foreach(control IN ITEMS clock period joystick-long)
    string(APPEND JW_AUDIO_CLOCK_CONTROL_SCRIPT "execute_process(COMMAND \"$<TARGET_FILE:jw-test-tom-cry>\" --expect-wrong-${control}
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 30)
if(NOT result STREQUAL \"1\" OR NOT error MATCHES \"wrong_expectation: ${control}\")
  message(FATAL_ERROR \"Control --expect-wrong-${control} was not rejected: \${result}: \${output}\${error}\")
endif()
")
  endforeach()
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/AudioClockControls.cmake" CONTENT "${JW_AUDIO_CLOCK_CONTROL_SCRIPT}")
  add_test(NAME jw_audio_clock_controls COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/AudioClockControls.cmake")
  set_tests_properties(jw_audio_clock_controls PROPERTIES TIMEOUT 30)
  list(APPEND JW_REQUIRED_TESTS jw_audio_clock_controls)
  add_executable(jw-test-eeprom tests/test_eeprom.c)
  target_include_directories(jw-test-eeprom PRIVATE src)
  target_link_libraries(jw-test-eeprom PRIVATE jaggywar)
  jw_c_target(jw-test-eeprom)
  # The script also requires an assertion for every row of the behavior table.
  add_test(NAME jw_eeprom COMMAND "${CMAKE_COMMAND}" "-DJW_EEPROM_TEST=$<TARGET_FILE:jw-test-eeprom>"
    "-DJW_CONTRACT=${CMAKE_CURRENT_SOURCE_DIR}/docs/native-contract.md"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/TestEepromTable.cmake")
  set_tests_properties(jw_eeprom PROPERTIES TIMEOUT 30)
  # Each control runs a guest scenario against a wrong expectation of the EEPROM
  # and must exit 1 with its marker.
  set(JW_EEPROM_CONTROLS "--expect-wrong-data|wrong_expectation" "--expect-write-while-disabled|wrong_expectation" "--expect-always-ready|wrong_expectation" "--partial-commit|not_atomic" "--expect-little-endian-save|wrong_expectation" "--expect-save-not-imported|wrong_expectation")
  set(JW_EEPROM_CONTROL_SCRIPT "cmake_minimum_required(VERSION 3.20)\n")
  foreach(control IN LISTS JW_EEPROM_CONTROLS)
    string(REPLACE "|" ";" control_parts "${control}")
    list(GET control_parts 0 control_mode)
    list(GET control_parts 1 control_marker)
    string(APPEND JW_EEPROM_CONTROL_SCRIPT "execute_process(COMMAND \"$<TARGET_FILE:jw-test-eeprom>\" ${control_mode}
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 30)
if(NOT result STREQUAL \"1\" OR NOT error MATCHES \"${control_marker}\")
  message(FATAL_ERROR \"Control ${control_mode} was not rejected: \${result}: \${output}\${error}\")
endif()
")
  endforeach()
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/EepromControls.cmake" CONTENT "${JW_EEPROM_CONTROL_SCRIPT}")
  add_test(NAME jw_eeprom_controls COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/EepromControls.cmake")
  set_tests_properties(jw_eeprom_controls PROPERTIES TIMEOUT 60)
  list(APPEND JW_REQUIRED_TESTS jw_eeprom jw_eeprom_controls)
  if(JW_HOST_FILE_ROUTE_AVAILABLE)
    add_test(NAME jw_tom_capture COMMAND "${CMAKE_COMMAND}"
      "-DJW_CLI=$<TARGET_FILE:jaggywar-headless>" "-DJW_TEST_TOM=$<TARGET_FILE:jw-test-tom>"
      "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/tom-capture/${JW_VERIFICATION_RUN_ID}"
      -P "${CMAKE_SOURCE_DIR}/tests/TestTomCapture.cmake")
    set_tests_properties(jw_tom_capture PROPERTIES TIMEOUT 30)
    add_test(NAME jw_audio_file COMMAND "${CMAKE_COMMAND}"
      "-DJW_CLI=$<TARGET_FILE:jaggywar-headless>" "-DJW_TEST_TOM=$<TARGET_FILE:jw-test-tom>"
      "-DJW_TEST_WAV=$<TARGET_FILE:jw-test-wav>"
      "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/audio-file/${JW_VERIFICATION_RUN_ID}"
      -P "${CMAKE_SOURCE_DIR}/tests/TestAudioFile.cmake")
    set_tests_properties(jw_audio_file PROPERTIES TIMEOUT 30)
  endif()
  add_test(NAME jw_tom_progress COMMAND jw-test-tom "${CMAKE_BINARY_DIR}/timer.jgd")
  set_tests_properties(jw_tom_progress PROPERTIES TIMEOUT 10 FIXTURES_REQUIRED jw_diagnostic)
  add_executable(jw-test-cpu-pairs tests/test_cpu_pairs.c)
  target_include_directories(jw-test-cpu-pairs PRIVATE src)
  target_link_libraries(jw-test-cpu-pairs PRIVATE jaggywar)
  jw_c_target(jw-test-cpu-pairs)
  add_test(NAME jw_cpu_pairs COMMAND jw-test-cpu-pairs)
  set_tests_properties(jw_cpu_pairs PROPERTIES TIMEOUT 20)
  add_executable(jw-test-exceptions tests/test_exceptions.c tests/opcode_classes.c)
  target_include_directories(jw-test-exceptions PRIVATE src)
  target_link_libraries(jw-test-exceptions PRIVATE jaggywar)
  jw_c_target(jw-test-exceptions)
  add_test(NAME jw_exceptions COMMAND jw-test-exceptions)
  set_tests_properties(jw_exceptions PROPERTIES TIMEOUT 60)
  add_test(NAME jw_exceptions_identity COMMAND jw-test-exceptions --identity "${CMAKE_BINARY_DIR}/catch.jgd" "${CMAKE_BINARY_DIR}/colorcard.jgd")
  set_tests_properties(jw_exceptions_identity PROPERTIES TIMEOUT 120 FIXTURES_REQUIRED "jw_catch_image;jw_colorcard_image")
  # The control corrupts one RAM byte of the profile 4 copy after the first chunk
  # and must be rejected at that chunk with the marker.
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/ExceptionsIdentityControl.cmake" CONTENT "cmake_minimum_required(VERSION 3.20)
execute_process(COMMAND \"$<TARGET_FILE:jw-test-exceptions>\" --expect-wrong-identity \"${CMAKE_BINARY_DIR}/catch.jgd\" \"${CMAKE_BINARY_DIR}/colorcard.jgd\"
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
if(NOT result STREQUAL \"1\" OR NOT error MATCHES \"identity_mismatch chunk=1 \")
  message(FATAL_ERROR \"The corrupted profile 4 copy was not rejected at the first compare: \${result}: \${output}\${error}\")
endif()
")
  add_test(NAME jw_exceptions_identity_control COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/ExceptionsIdentityControl.cmake")
  set_tests_properties(jw_exceptions_identity_control PROPERTIES TIMEOUT 120 FIXTURES_REQUIRED "jw_catch_image;jw_colorcard_image")
  # Each control runs a deliberately wrong expectation of the exception rows and
  # must exit 1 with its marker.
  set(JW_EXCEPTION_CONTROLS "--expect-wrong|wrong_expectation" "--wrong-vector|wrong_expectation" "--wrong-chk-flags|wrong_expectation" "--wrong-refusal|wrong_expectation" "--partial-commit|not_atomic" "--wrong-stack|wrong_expectation" "--wrong-privilege|wrong_expectation" "--wrong-pc|wrong_expectation" "--wrong-interrupt-stack|wrong_expectation" "--misclassify-privileged|privilege_mismatch" "--wrong-aerr-pc|wrong_expectation" "--wrong-aerr-vector|wrong_expectation" "--wrong-aerr-status|wrong_expectation" "--wrong-aerr-offset4|wrong_expectation" "--wrong-aerr-offset8|wrong_expectation" "--wrong-aerr-digest|wrong_expectation")
  set(JW_EXCEPTION_CONTROL_SCRIPT "cmake_minimum_required(VERSION 3.20)\n")
  foreach(control IN LISTS JW_EXCEPTION_CONTROLS)
    string(REPLACE "|" ";" control_parts "${control}")
    list(GET control_parts 0 control_mode)
    list(GET control_parts 1 control_marker)
    string(APPEND JW_EXCEPTION_CONTROL_SCRIPT "execute_process(COMMAND \"$<TARGET_FILE:jw-test-exceptions>\" ${control_mode}
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 30)
if(NOT result STREQUAL \"1\" OR NOT error MATCHES \"${control_marker}\")
  message(FATAL_ERROR \"Control ${control_mode} was not rejected: \${result}: \${output}\${error}\")
endif()
")
  endforeach()
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/ExceptionsControls.cmake" CONTENT "${JW_EXCEPTION_CONTROL_SCRIPT}")
  add_test(NAME jw_exceptions_controls COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/ExceptionsControls.cmake")
  set_tests_properties(jw_exceptions_controls PROPERTIES TIMEOUT 60)
  add_executable(jw-test-cpu-breadth tests/test_cpu_breadth.c)
  target_include_directories(jw-test-cpu-breadth PRIVATE src)
  target_link_libraries(jw-test-cpu-breadth PRIVATE jaggywar)
  jw_c_target(jw-test-cpu-breadth)
  add_test(NAME jw_cpu_breadth COMMAND jw-test-cpu-breadth)
  set_tests_properties(jw_cpu_breadth PROPERTIES TIMEOUT 20)
  # The final evidence audit and its nine negative controls. The bare executable
  # reads the documents and the generated corpus script from the paths compiled in.
  target_compile_definitions(jw-test-cpu-breadth PRIVATE
    JW_AUDIT_SOURCE_DIR="${CMAKE_SOURCE_DIR}" JW_AUDIT_BUILD_DIR="${CMAKE_BINARY_DIR}")
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/CpuBreadthAudit.cmake" CONTENT "cmake_minimum_required(VERSION 3.20)
function(audit_run flag expected marker)
  execute_process(COMMAND \"$<TARGET_FILE:jw-test-cpu-breadth>\" --audit \${flag}
      --source-dir \"${CMAKE_SOURCE_DIR}\" --build-dir \"${CMAKE_BINARY_DIR}\"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 20)
  if(NOT result STREQUAL \"\${expected}\" OR (NOT \"\${marker}\" STREQUAL \"\" AND NOT error MATCHES \"\${marker}\"))
    message(FATAL_ERROR \"Audit \${flag} exited \${result}, expected \${expected} with \${marker}: \${output}\${error}\")
  endif()
  if(\"\${expected}\" STREQUAL \"0\")
    message(\"\${output}\")
  endif()
endfunction()
audit_run(\"\" 0 \"\")
audit_run(--drop-flag 1 audit_a)
audit_run(--duplicate-row 1 audit_b)
audit_run(--hide-vector 1 audit_c)
audit_run(--drop-digest 1 audit_d)
audit_run(--wrong-figure 1 audit_e)
audit_run(--structure-only 1 audit_f)
audit_run(--leave-pending 1 audit_g)
audit_run(--drop-class-row 1 \"audit_b: slice 6 family ILLEGAL_LINEA.p4 pair f000/a000 equals 0 corpus rows\")
audit_run(--drop-p4-flag 1 \"audit_b: slice 6 family TRAP.p4 pair fff0/4e40 equals 0 corpus rows\")
")
  add_test(NAME jw_cpu_breadth_audit COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/CpuBreadthAudit.cmake")
  set_tests_properties(jw_cpu_breadth_audit PROPERTIES TIMEOUT 120)
  add_executable(jw-test-opcode-classes tests/test_opcode_classes.c tests/opcode_classes.c)
  target_include_directories(jw-test-opcode-classes PRIVATE src tests)
  target_link_libraries(jw-test-opcode-classes PRIVATE jaggywar)
  jw_c_target(jw-test-opcode-classes)
  add_test(NAME jw_opcode_classes COMMAND jw-test-opcode-classes)
  set_tests_properties(jw_opcode_classes PROPERTIES TIMEOUT 60)
  # Each control must make the comparison fail with its marker; the isolation
  # check keeps the manual-derived table free of project headers and out of every
  # library target.
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/OpcodeClassControls.cmake" CONTENT "cmake_minimum_required(VERSION 3.20)
function(class_rejected flag marker)
  execute_process(COMMAND \"$<TARGET_FILE:jw-test-opcode-classes>\" \${flag}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
  if(NOT result STREQUAL \"1\" OR NOT error MATCHES \"\${marker}\")
    message(FATAL_ERROR \"Classification control \${flag} was not rejected for \${marker}: \${result}: \${output}\${error}\")
  endif()
endfunction()
class_rejected(--flip-class class_mismatch)
class_rejected(--drop-evidence accepted_uncovered)
class_rejected(--misclassify accepted_not_legal)
class_rejected(--grow-profile1 \"dead_row|profile1_set\")
class_rejected(--p4-flip-class p4_class_mismatch)
class_rejected(--p4-drop-evidence accepted_uncovered)
class_rejected(--p4-misclassify p4_class_mismatch)
class_rejected(--p4-wrong-vector p4_class_mismatch)
class_rejected(--p4-drop-class-row p4_class_uncovered)
class_rejected(--ratchet-mutate ratchet_mismatch)
foreach(name opcode_classes.c opcode_classes.h expected_accepted_sets.h)
  file(READ \"${CMAKE_SOURCE_DIR}/tests/\${name}\" text)
  string(REGEX MATCHALL \"#include \\\"[^\\\"]*\\\"\" includes \"\${text}\")
  if(name STREQUAL \"opcode_classes.c\")
    set(allowed \"#include \\\"opcode_classes.h\\\"\")
  else()
    set(allowed \"\")
  endif()
  if(NOT \"\${includes}\" STREQUAL \"\${allowed}\")
    message(FATAL_ERROR \"tests/\${name} includes a project header: \${includes}\")
  endif()
endforeach()
file(READ \"${CMAKE_SOURCE_DIR}/CMakeLists.txt\" cmake_text)
string(REGEX MATCHALL \"add_library\\\\([^)]*opcode_classes\" libraries \"\${cmake_text}\")
if(libraries)
  message(FATAL_ERROR \"a library target lists the classification table: \${libraries}\")
endif()
")
  add_test(NAME jw_opcode_classes_controls COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/OpcodeClassControls.cmake")
  set_tests_properties(jw_opcode_classes_controls PROPERTIES TIMEOUT 120)
  add_executable(jw-test-compiled-devices tests/test_compiled_devices.c)
  target_include_directories(jw-test-compiled-devices PRIVATE src)
  target_link_libraries(jw-test-compiled-devices PRIVATE jaggywar)
  jw_c_target(jw-test-compiled-devices)
  add_test(NAME jw_compiled_devices COMMAND jw-test-compiled-devices)
  set_tests_properties(jw_compiled_devices PROPERTIES TIMEOUT 10)
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/CompiledDevicesControls.cmake" CONTENT [=[
cmake_minimum_required(VERSION 3.20)
execute_process(COMMAND "$<TARGET_FILE:jw-test-compiled-devices>" --wrong-palette-long
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 15)
if(NOT result STREQUAL "1" OR NOT error MATCHES "wrong_expectation: palette-long")
  message(FATAL_ERROR "Compiled-device control --wrong-palette-long was not rejected: ${result}: ${output}${error}")
endif()
execute_process(COMMAND "$<TARGET_FILE:jw-test-compiled-devices>" --wrong-gpu-ram-long
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 15)
if(NOT result STREQUAL "1" OR NOT error MATCHES "wrong_expectation: gpu-ram-long")
  message(FATAL_ERROR "Compiled-device control --wrong-gpu-ram-long was not rejected: ${result}: ${output}${error}")
endif()
execute_process(COMMAND "$<TARGET_FILE:jw-test-compiled-devices>" --wrong-gpu-ram-read
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 15)
if(NOT result STREQUAL "1" OR NOT error MATCHES "wrong_expectation: gpu-ram-read")
  message(FATAL_ERROR "Compiled-device control --wrong-gpu-ram-read was not rejected: ${result}: ${output}${error}")
endif()
]=])
  add_test(NAME jw_compiled_devices_controls COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/CompiledDevicesControls.cmake")
  set_tests_properties(jw_compiled_devices_controls PROPERTIES TIMEOUT 20)
  add_executable(jw-test-cpu tests/test_cpu.c)
  target_include_directories(jw-test-cpu PRIVATE src)
  target_link_libraries(jw-test-cpu PRIVATE jaggywar)
  jw_c_target(jw-test-cpu)
  set(fixture_script [=[
cmake_minimum_required(VERSION 3.20)
function(run_ok)
  execute_process(COMMAND ${ARGV} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 5)
  if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Fixture subprocess failed: ${result}: ${output}${error}")
  endif()
endfunction()
set(dir "@CMAKE_BINARY_DIR@")
set(encoder "$<TARGET_FILE:jaggywar-diagnostic>")
set(checker "$<TARGET_FILE:jw-test-cpu>")
run_ok("${encoder}" --self-test)
run_ok("${encoder}" timer "${dir}/timer.jgd")
run_ok("${encoder}" timer "${dir}/timer-changed.jgd" 5)
run_ok("${encoder}" cpu "${dir}/diagnostic-a.jgd")
run_ok("${encoder}" cpu "${dir}/diagnostic-b.jgd")
run_ok("${encoder}" cpu "${dir}/diagnostic-changed.jgd" 41)
file(SHA256 "${dir}/timer.jgd" timer_digest)
file(SHA256 "${dir}/timer-changed.jgd" timer_changed_digest)
file(SHA256 "${dir}/diagnostic-a.jgd" a)
file(SHA256 "${dir}/diagnostic-b.jgd" b)
file(SHA256 "${dir}/diagnostic-changed.jgd" changed)
if(NOT a STREQUAL b OR a STREQUAL changed)
  message(FATAL_ERROR "Fixture rebuild or perturbation was not meaningful")
endif()
run_ok("${checker}" --fixture "${dir}/diagnostic-a.jgd" 128)
run_ok("${checker}" --fixture "${dir}/diagnostic-changed.jgd" 42)
execute_process(COMMAND "${checker}" --fixture "${dir}/diagnostic-a.jgd" 42 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 5)
file(WRITE "${dir}/fixture-wrong-expectation.log" "${result}\n${output}${error}")
if(NOT result STREQUAL "1" OR NOT error MATCHES "s.d")
  message(FATAL_ERROR "Wrong marker did not fail semantically: ${result}: ${output}${error}")
endif()
foreach(bad IN ITEMS -1 128 1x +1 99999999999)
  execute_process(COMMAND "${encoder}" cpu "${dir}/invalid.jgd" "${bad}" RESULT_VARIABLE result TIMEOUT 5)
  if(NOT result STREQUAL "2")
    message(FATAL_ERROR "Encoder accepted invalid option ${bad}")
  endif()
endforeach()
run_ok("@CMAKE_COMMAND@" -E compare_files "${dir}/diagnostic-a.jgd" "${dir}/diagnostic-b.jgd")
file(SHA256 "@CMAKE_SOURCE_DIR@/fixtures/diagnostic.c" source)
file(SIZE "${dir}/diagnostic-a.jgd" size)
file(WRITE "${dir}/diagnostic-manifest.txt" "encoder_source_sha256=${source}\nimage_sha256=${a}\nimage_bytes=${size}\ntimer_image_sha256=${timer_digest}\ntimer_changed_image_sha256=${timer_changed_digest}\nchanged_image_sha256=${changed}\ncompiler=@CMAKE_C_COMPILER_ID@ @CMAKE_C_COMPILER_VERSION@\ncmake=@CMAKE_VERSION@\nprofile=1 JGD1 direct-load\nsource=original project code; assets/imports=none; distribution_license=pending\n")
]=])
  string(CONFIGURE "${fixture_script}" fixture_configured @ONLY)
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/FixtureRebuild.cmake" CONTENT "${fixture_configured}")
  add_test(NAME jw_fixture_rebuild COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/FixtureRebuild.cmake")
  set_tests_properties(jw_fixture_rebuild PROPERTIES TIMEOUT 15 FIXTURES_SETUP jw_diagnostic)
  add_test(NAME jw_cpu_vectors COMMAND jw-test-cpu)
  set_tests_properties(jw_cpu_vectors PROPERTIES TIMEOUT 10)
  add_test(NAME jw_cpu_progress COMMAND jw-test-machine cpu)
  set_tests_properties(jw_cpu_progress PROPERTIES TIMEOUT 10)
  add_test(NAME jw_loader COMMAND jw-test-machine loader)
  add_test(NAME jw_fixture COMMAND jw-test-machine --write-fixture "${CMAKE_BINARY_DIR}/authored.jgd")
  set_tests_properties(jw_fixture PROPERTIES FIXTURES_SETUP jw_content)
  set_tests_properties(jw_loader jw_fixture PROPERTIES TIMEOUT 10)
  if(JW_HOST_FILE_ROUTE_AVAILABLE)
    add_test(NAME jw_cli_admit COMMAND jaggywar-headless admit --profile 1 --content "${CMAKE_BINARY_DIR}/authored.jgd")
    set_tests_properties(jw_cli_admit PROPERTIES FIXTURES_REQUIRED jw_content PASS_REGULAR_EXPRESSION "\"status\":\"ok\",\"admitted\":true.*\"executed\":false" TIMEOUT 10)
  endif()
  add_test(NAME jw_api_failures COMMAND jw-test-machine api)
  set_tests_properties(jw_api_failures PROPERTIES TIMEOUT 10)
  if(JW_HOST_FILE_ROUTE_AVAILABLE)
    add_test(NAME jw_cli_probe COMMAND jaggywar-headless probe --profile 1 --content "${CMAKE_BINARY_DIR}/authored.jgd" --steps 0)
    set_tests_properties(jw_cli_probe PROPERTIES TIMEOUT 10 FIXTURES_REQUIRED jw_content PASS_REGULAR_EXPRESSION "\"actual_steps\":0.*\"executed\":false")
  endif()
  add_test(NAME jw_cli_unavailable_host COMMAND "${CMAKE_COMMAND}" "-DJW_UNAVAILABLE_CLI=${JW_UNAVAILABLE_HOST_CLI}"
    "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/cli-unavailable-host" -DJW_UNQUALIFIED_HOST=ON
    -P "${CMAKE_SOURCE_DIR}/tests/TestCli.cmake")
  set_tests_properties(jw_cli_unavailable_host PROPERTIES TIMEOUT 10)
  add_test(NAME jw_cli_matrix COMMAND "${CMAKE_COMMAND}" "-DJW_CLI=$<TARGET_FILE:jaggywar-headless>"
    "-DJW_HOST_FILE_ROUTE=${JW_HOST_FILE_ROUTE_AVAILABLE}"
    "-DJW_TEST_MACHINE=$<TARGET_FILE:jw-test-machine>" "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/cli-matrix"
    "-DJW_DEVELOPMENT_IMAGE=${CMAKE_BINARY_DIR}/development.jgd"
    -P "${CMAKE_SOURCE_DIR}/tests/TestCli.cmake")
  set_tests_properties(jw_cli_matrix PROPERTIES TIMEOUT 30)
  if(JW_HOST_FILE_ROUTE_AVAILABLE)
    set_tests_properties(jw_cli_matrix PROPERTIES FIXTURES_REQUIRED jw_development_images)
  endif()
  if(JW_HOST_FILE_ROUTE_AVAILABLE)
    add_test(NAME jw_headless_progress COMMAND "${CMAKE_COMMAND}" "-DJW_CLI=$<TARGET_FILE:jaggywar-headless>"
      "-DJW_TEST_MACHINE=$<TARGET_FILE:jw-test-machine>" "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/headless-progress"
      "-DJW_PROGRESS=ON" "-DJW_TIMER=${CMAKE_BINARY_DIR}/timer.jgd" "-DJW_TIMER_CHANGED=${CMAKE_BINARY_DIR}/timer-changed.jgd"
      -P "${CMAKE_SOURCE_DIR}/tests/TestCli.cmake")
    set_tests_properties(jw_headless_progress PROPERTIES TIMEOUT 30 FIXTURES_REQUIRED jw_diagnostic)
    add_test(NAME jw_headless_failures COMMAND "${CMAKE_COMMAND}" "-DJW_CLI=$<TARGET_FILE:jaggywar-headless>"
      "-DJW_TEST_MACHINE=$<TARGET_FILE:jw-test-machine>" "-DJW_TEST_PROGRESS=$<TARGET_FILE:jw-test-progress>"
      "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/headless-failures" "-DJW_FAILURES=ON" "-DJW_TIMER=${CMAKE_BINARY_DIR}/timer.jgd"
      -P "${CMAKE_SOURCE_DIR}/tests/TestCli.cmake")
    set_tests_properties(jw_headless_failures PROPERTIES TIMEOUT 30 FIXTURES_REQUIRED jw_diagnostic)
    add_test(NAME jw_progress_evidence_controls COMMAND "${CMAKE_COMMAND}" "-DJW_CLI=$<TARGET_FILE:jaggywar-headless>"
      "-DJW_TEST_PROGRESS=$<TARGET_FILE:jw-test-progress>" "-DJW_PROGRESS_EVIDENCE=ON"
      "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/progress-evidence" "-DJW_TIMER=${CMAKE_BINARY_DIR}/timer.jgd"
      -P "${CMAKE_SOURCE_DIR}/tests/TestVerification.cmake")
    set_tests_properties(jw_progress_evidence_controls PROPERTIES TIMEOUT 15 FIXTURES_REQUIRED jw_diagnostic)
  endif()
  add_test(NAME jw_verification_controls COMMAND "${CMAKE_COMMAND}"
    "-DJW_TEST_MACHINE=$<TARGET_FILE:jw-test-machine>" "-DJW_CTEST=${CMAKE_CTEST_COMMAND}"
    "-DJW_GUARD=${CMAKE_SOURCE_DIR}/cmake/TestInventory.cmake" "-DJW_TEST_DIR=${CMAKE_BINARY_DIR}/verification-controls" "-DJW_BINARY=${CMAKE_BINARY_DIR}"
    "-DJW_CANONICAL_RUN_ID=${JW_VERIFICATION_RUN_ID}" "-DJW_DEVELOPMENT_REBUILD=${JW_REBUILD_DEVELOPMENT_GUEST}"
    -P "${CMAKE_SOURCE_DIR}/tests/TestVerification.cmake")
  set_tests_properties(jw_verification_controls PROPERTIES TIMEOUT 60 FIXTURES_REQUIRED "jw_timed_image;jw_catch_image;jw_menu_input_image;jw_dsp_lifecycle_image;jw_colorcard_image;jw_bitmap320_image;jw_exceptions_image;jw_arith_ea_image;jw_aerr_recovery_image")
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/GuestCheckers.cmake" CONTENT
    "set(JW_GUEST_CHECKER_timed [==[$<TARGET_FILE:jw-test-timed>]==])\nset(JW_GUEST_CHECKER_catch [==[$<TARGET_FILE:jw-test-game>]==])\nset(JW_GUEST_CHECKER_menu_input [==[$<TARGET_FILE:jw-test-menu-input>]==])\nset(JW_GUEST_CHECKER_dsp_lifecycle [==[$<TARGET_FILE:jw-test-dsp-lifecycle>]==])\nset(JW_GUEST_CHECKER_colorcard [==[$<TARGET_FILE:jw-test-colorcard>]==])\nset(JW_GUEST_CHECKER_bitmap320 [==[$<TARGET_FILE:jw-test-bitmap320>]==])\nset(JW_GUEST_CHECKER_exceptions [==[$<TARGET_FILE:jw-test-exceptions-guest>]==])\nset(JW_GUEST_CHECKER_arith_ea [==[$<TARGET_FILE:jw-test-arith-ea-guest>]==])\nset(JW_GUEST_CHECKER_aerr_recovery [==[$<TARGET_FILE:jw-test-aerr-recovery>]==])\n")
endif()

file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/RequiredTests.cmake" CONTENT "set(JW_REQUIRED_TESTS ${JW_REQUIRED_TESTS})\n")
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/HostTests.cmake" CONTENT "set(JW_HOST_TESTS ${JW_HOST_TESTS})\n")
if(CMAKE_BUILD_TYPE STREQUAL "Release" AND NOT JW_HOST_FILE_ROUTE_AVAILABLE)
  list(APPEND JW_UNAVAILABLE_FILE_ROUTE_TESTS jw_installed_gameplay jw_installed_gameplay_controls)
endif()
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/GameplayTests.cmake" CONTENT
  "set(JW_GAMEPLAY_TESTS ${JW_GAMEPLAY_TESTS})\nset(JW_GAMEPLAY_INSTALLED_AVAILABLE ${JW_GAMEPLAY_INSTALLED_AVAILABLE})\nset(JW_GAMEPLAY_ARTIFACT_AVAILABLE ${JW_GAMEPLAY_ARTIFACT_AVAILABLE})\n")
if(JW_BUILD_NATIVE_HOST AND CMAKE_SYSTEM_NAME STREQUAL Darwin AND CMAKE_SYSTEM_PROCESSOR STREQUAL arm64)
  set(JW_VERIFICATION_SCOPE selected-macos-native-play)
endif()
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/VerificationScope.cmake"
  CONTENT "set(JW_VERIFICATION_SCOPE ${JW_VERIFICATION_SCOPE})\nset(JW_UNAVAILABLE_FILE_ROUTE_TESTS ${JW_UNAVAILABLE_FILE_ROUTE_TESTS})\nset(JW_HOST_FILE_ROUTE_AVAILABLE ${JW_HOST_FILE_ROUTE_AVAILABLE})\n")
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/VerificationMetadata.cmake"
  CONTENT "set(JW_COMPILER_ID [==[${CMAKE_C_COMPILER_ID}]==])\nset(JW_COMPILER_VERSION [==[${CMAKE_C_COMPILER_VERSION}]==])\nset(JW_HOST_SYSTEM [==[${CMAKE_SYSTEM_NAME}]==])\nset(JW_HOST_PROCESSOR [==[${CMAKE_SYSTEM_PROCESSOR}]==])\nset(JW_BUILD_CONFIG [==[$<CONFIG>]==])\nset(JW_INSTRUMENTED ${JW_ENABLE_SANITIZERS})\n")
include(CMakePackageConfigHelpers)
configure_package_config_file(cmake/JaggywarConfig.cmake.in "${CMAKE_CURRENT_BINARY_DIR}/JaggywarConfig.cmake"
  INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/Jaggywar")
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/JaggywarConfigVersion.cmake"
  VERSION "${PROJECT_VERSION}" COMPATIBILITY ExactVersion)
install(TARGETS jaggywar EXPORT JaggywarTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Core)
install(EXPORT JaggywarTargets NAMESPACE Jaggywar:: DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/Jaggywar" COMPONENT Core)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/JaggywarConfig.cmake" "${CMAKE_CURRENT_BINARY_DIR}/JaggywarConfigVersion.cmake"
  DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/Jaggywar" COMPONENT Core)
install(TARGETS jaggywar-headless
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Core
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT Core)
install(FILES include/jaggywar/jaggywar.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/jaggywar COMPONENT Core)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/doc/jaggywar COMPONENT Core)
install(DIRECTORY docs/ DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/doc/jaggywar COMPONENT Core
  FILES_MATCHING PATTERN "*.md" PATTERN "native-play.md" EXCLUDE PATTERN "libretro.md" EXCLUDE)

# The timeouts above are for uninstrumented builds. jw_cpu_support_set generates
# the summary and forms once and passes them to every control; the Debug gate run
# on 2026-12-20 measured 2 s against its 60 s bound, down from 45 s before the
# reduction. It has taken 75 s instrumented, which the 3x multiplier below covers.
if(BUILD_TESTING AND JW_ENABLE_SANITIZERS)
  get_property(tests DIRECTORY PROPERTY TESTS)
  foreach(test IN LISTS tests)
    get_test_property(${test} TIMEOUT seconds)
    if(seconds)
      math(EXPR seconds "${seconds}*3")
      set_tests_properties(${test} PROPERTIES TIMEOUT ${seconds})
    endif()
  endforeach()
endif()
