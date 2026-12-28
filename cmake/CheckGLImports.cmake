# A loader pointer imported as an OpenGL32 function crashes on first use.
execute_process(COMMAND "${OBJDUMP}" -p "${CORE}" OUTPUT_VARIABLE pe RESULT_VARIABLE result)
if(result OR NOT pe MATCHES "[ \t]z_glGetString[\r\n]" OR pe MATCHES "[ \t]glGetString[\r\n]")
  message(FATAL_ERROR "Expected the render DLL's z_glGetString data import in ${CORE}")
endif()
