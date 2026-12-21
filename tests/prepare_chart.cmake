execute_process(COMMAND "${CLIENT}" --prepare "${FILE}" 5489 RANDOM 5489 1
    RESULT_VARIABLE status OUTPUT_VARIABLE output)
if(NOT status STREQUAL "0" OR NOT output MATCHES "RANDOM seed 5489: 6 3 4 7 5 1 2 S"
   OR NOT output MATCHES "RANDOM seed 1: 4 3 2 7 5 6 1 S")
    message(FATAL_ERROR "Unexpected preparation result ${status}: ${output}")
endif()
execute_process(COMMAND "${CLIENT}" --prepare "${FILE}" 5489 RANDOM 1 x
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status STREQUAL "1" OR NOT output STREQUAL "" OR NOT error MATCHES "decimal seed")
    message(FATAL_ERROR "Invalid lane seed did not fail cleanly")
endif()
