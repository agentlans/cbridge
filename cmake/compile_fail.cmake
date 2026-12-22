# cmake -DCASE=n -DPATTERN=regex -DCOMMAND=compiler;args -DSOURCE=file -P compile_fail.cmake
# Passes if the case fails to compile with a matching diagnostic; case 0 must compile.
execute_process(COMMAND ${COMMAND} -DCASE=${CASE} ${SOURCE}
  RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(CASE EQUAL 0)
  if(NOT status EQUAL 0)
    message(FATAL_ERROR "the baseline must compile:\n${out}${err}")
  endif()
elseif(status EQUAL 0)
  message(FATAL_ERROR "case ${CASE} compiled")
elseif(NOT "${out}${err}" MATCHES "${PATTERN}")
  message(FATAL_ERROR "case ${CASE} failed for another reason than '${PATTERN}':\n${out}${err}")
endif()
