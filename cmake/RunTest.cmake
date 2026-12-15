# Runs a QtTest executable with the file logger and prints the log when the test
# fails. QtTest on Windows does not write to stdout when started by CTest, so a
# file log is the portable way to surface failing assertions.
if(NOT DEFINED TEST_EXE)
    message(FATAL_ERROR "TEST_EXE is required")
endif()
if(NOT DEFINED OUT)
    message(FATAL_ERROR "OUT is required")
endif()
execute_process(COMMAND "${TEST_EXE}" -o "${OUT},txt" RESULT_VARIABLE result)
if(NOT result EQUAL 0 AND EXISTS "${OUT}")
    file(READ "${OUT}" output)
    message("${output}")
endif()
if(NOT result EQUAL 0)
    message(FATAL_ERROR "Test failed with exit code ${result}")
endif()
