cmake_minimum_required(VERSION 3.20)
# Runs the EEPROM regressions and requires each row of the behavior table to be
# bound to a passing assertion: jw-test-eeprom prints "row <id>" for each one.
#   JW_EEPROM_TEST  the built jw-test-eeprom (required)
#   JW_CONTRACT     docs/native-contract.md (required)
function(jw_table_ids text out)
  string(REGEX MATCHALL "\n\\| EE-[A-Z][0-9]+ \\|" rows "${text}")
  string(REGEX MATCHALL "EE-[A-Z][0-9]+" ids "${rows}")
  list(SORT ids)
  set(${out} "${ids}" PARENT_SCOPE)
endfunction()

execute_process(COMMAND "${JW_EEPROM_TEST}" RESULT_VARIABLE result
  OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 25)
if(NOT result STREQUAL "0")
  message(FATAL_ERROR "jw-test-eeprom failed: ${result}\n${output}${errors}")
endif()
string(REGEX MATCHALL "row EE-[A-Z][0-9]+" lines "${output}")
string(REGEX MATCHALL "EE-[A-Z][0-9]+" asserted "${lines}")
list(SORT asserted)
file(READ "${JW_CONTRACT}" contract)
jw_table_ids("${contract}" tabled)

set(unasserted ${tabled})
if(asserted)
  list(REMOVE_ITEM unasserted ${asserted})
endif()
set(untabled ${asserted})
if(tabled)
  list(REMOVE_ITEM untabled ${tabled})
endif()
# Unequal lists with no difference mean that the table repeats an id.
if(NOT tabled OR NOT tabled STREQUAL asserted)
  message(FATAL_ERROR "JW_EEPROM_TABLE: table and assertions differ; "
    "rows without an assertion: [${unasserted}]; assertions without a row: [${untabled}]")
endif()

# Control: one more table row must be noticed.
jw_table_ids("${contract}\n| EE-Z9 | control | Policy |" extended)
if(extended STREQUAL asserted)
  message(FATAL_ERROR "JW_EEPROM_TABLE: an added row was not noticed")
endif()
