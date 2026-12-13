execute_process(
    COMMAND "${LLVM_NM}" --extern-only --defined-only --format=posix "${OBJECT_FILE}"
    RESULT_VARIABLE status OUTPUT_VARIABLE defined ERROR_VARIABLE errors)
if(NOT status EQUAL 0)
    message(FATAL_ERROR "Cannot inspect C callback object definitions: ${errors}")
endif()
string(REPLACE "\r" "" defined "${defined}")
string(REGEX MATCHALL "[^\n]+" definitions "${defined}")
foreach(line IN LISTS definitions)
    if(line MATCHES "joyeer[.]c_callback" OR line MATCHES "^_?onEvent ")
        message(FATAL_ERROR "Unexpected externally exported C callback symbol: ${line}")
    endif()
endforeach()

if(REQUIRE_INTERNAL_CALLBACK_SYMBOL)
    execute_process(
        COMMAND "${LLVM_NM}" --defined-only --format=posix "${OBJECT_FILE}"
        RESULT_VARIABLE local_status OUTPUT_VARIABLE all_defined ERROR_VARIABLE local_errors)
    if(NOT local_status EQUAL 0)
        message(FATAL_ERROR "Cannot inspect local C callback symbols: ${local_errors}")
    endif()
    if(NOT all_defined MATCHES "joyeer[.]c_callback")
        message(FATAL_ERROR "Expected internal joyeer.c_callback adapter symbol in ${OBJECT_FILE}, found:\n${all_defined}")
    endif()
endif()
