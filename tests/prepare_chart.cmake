execute_process(COMMAND "${CLIENT}" --prepare "${FILE}" 5489 RANDOM 5489 1
    RESULT_VARIABLE status OUTPUT_VARIABLE output)
if(NOT status STREQUAL "0" OR NOT output MATCHES "RANDOM seed 5489: 6 3 4 7 5 1 2 S"
   OR NOT output MATCHES "RANDOM seed 1: 4 3 2 7 5 6 1 S")
    message(FATAL_ERROR "Unexpected preparation result ${status}: ${output}")
endif()

function(expect_failure)
    execute_process(COMMAND "${CLIENT}" --prepare ${ARGN}
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status STREQUAL "1" OR NOT output STREQUAL "" OR error STREQUAL "")
        message(FATAL_ERROR "Did not fail cleanly: ${ARGN}")
    endif()
endfunction()

expect_failure("${FILE}" 5489 RANDOM 1 x)
expect_failure("${FILE}" x NORMAL 1)
expect_failure("${FILE}" 1 UNKNOWN 1)
expect_failure("${FILE}.absent.bms" 1 NORMAL 1)
set(invalid "${CMAKE_CURRENT_BINARY_DIR}/invalid-chart.bms")
file(WRITE "${invalid}" "#00159:01\n")
expect_failure("${invalid}" 1 MIRROR 1)
file(REMOVE "${invalid}")
