# Passes if the program exits with the status its assertion handler uses.
execute_process(COMMAND ${PROGRAM} ${CASE} RESULT_VARIABLE status)
if(NOT status EQUAL 42)
  message(FATAL_ERROR "precondition ${CASE}: expected status 42, got ${status}")
endif()
