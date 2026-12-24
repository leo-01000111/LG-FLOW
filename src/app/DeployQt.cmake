# Runs windeployqt quietly: -DTOOL=<windeployqt> -DEXE=<exe>.
# Its output is shown only when it fails; with a Qt installed without
# qttranslations it otherwise warns on every build, although none are deployed.
execute_process(
    COMMAND "${TOOL}" --no-translations --no-compiler-runtime --no-system-d3d-compiler
            --no-opengl-sw "${EXE}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "windeployqt failed (${result}):\n${output}")
endif()
