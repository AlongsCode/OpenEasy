# Keep spaces in checkout paths away from GNU ar's MRI parser.
file(WRITE merge.mri "create combined.a\n")
foreach(lib ARCHIVE TORRENT SSL CRYPTO)
    file(CREATE_LINK "${${lib}}" "merge-${lib}.a" SYMBOLIC)
    file(APPEND merge.mri "addlib merge-${lib}.a\n")
endforeach()
file(APPEND merge.mri "save\nend\n")
execute_process(COMMAND "${AR}" -M INPUT_FILE merge.mri COMMAND_ERROR_IS_FATAL ANY)
file(RENAME combined.a "${ARCHIVE}")
