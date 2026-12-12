execute_process(COMMAND "${PRIMESIEVE}" 100 --dist=100 -q
                RESULT_VARIABLE result OUTPUT_VARIABLE output
                OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT result STREQUAL "0" OR NOT output STREQUAL "21")
    message(FATAL_ERROR "Expected 21 primes in [100, 200], got '${output}' (exit ${result})")
endif()

execute_process(COMMAND "${PRIMESIEVE}" 100 --dist=18446744073709551531 -q
                RESULT_VARIABLE result ERROR_VARIABLE error)
if(NOT result STREQUAL "1" OR NOT error MATCHES "START \\+ DIST exceeds")
    message(FATAL_ERROR "Expected the distance overflow to be rejected (exit ${result}): ${error}")
endif()
