# SPDX-License-Identifier: MIT
string(RANDOM LENGTH 16 ALPHABET 0123456789abcdef suffix)
set(scratch "${TEST_ROOT}-${suffix}")
file(MAKE_DIRECTORY "${scratch}")
execute_process(COMMAND "${TEST_BINARY}" "${scratch}" RESULT_VARIABLE result)
file(REMOVE_RECURSE "${scratch}")
if(NOT result EQUAL 0)
 message(FATAL_ERROR "Clock core regression failed: ${result}")
endif()
