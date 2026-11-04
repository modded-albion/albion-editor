# Make sure that Ninja knows every file that each shader reads. Run with cmake -P after a build:
#   -DNINJA=<ninja> -DBUILD_DIR=<build folder> -DOUTPUTS=<generated headers, separated by |>
# A shader with no record, or with a record that does not name bgfx_shader.sh and its varying file, makes the check
# fail. Such a shader would not rebuild when an included file changes.

string(REPLACE "|" ";" outputs "${OUTPUTS}")
set(failures 0)
foreach (output ${outputs})
  file(RELATIVE_PATH relative "${BUILD_DIR}" "${output}")
  execute_process(
    COMMAND "${NINJA}" -C "${BUILD_DIR}" -t deps "${relative}"
    OUTPUT_VARIABLE deps
    RESULT_VARIABLE result
  )
  # Character classes, not backslashes, so that the patterns need no escape sequences. A shader reads its own varying
  # file (varying.def.sc or varying_<name>.def.sc).
  if (NOT result EQUAL 0
      OR NOT deps MATCHES "[(]VALID[)]"
      OR NOT deps MATCHES "bgfx_shader[.]sh"
      OR NOT deps MATCHES "varying[_A-Za-z]*[.]def[.]sc"
  )
    message(SEND_ERROR "The shader ${relative} has no complete dependency record:\n${deps}")
    math(EXPR failures "${failures} + 1")
  endif ()
endforeach ()
list(LENGTH outputs count)
if (failures GREATER 0)
  message(FATAL_ERROR "${failures} of ${count} shaders do not track their includes")
endif ()
message(STATUS "All ${count} shaders track their includes")
