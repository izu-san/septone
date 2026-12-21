execute_process(COMMAND "${CLIENT}" RESULT_VARIABLE status ERROR_VARIABLE diagnostic)
if(NOT status STREQUAL "1" OR NOT diagnostic MATCHES "SDL_Init: [^\n]+")
    message(FATAL_ERROR "Expected SDL_Init failure, got ${status}: ${diagnostic}")
endif()
