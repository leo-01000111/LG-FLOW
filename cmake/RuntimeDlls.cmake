# Copy (or check) the DLLs a Windows executable loads, directly or transitively.
#
#   cmake -DEXE=<exe> [-DSEARCH_DIRS=<dir;...>] [-DDUMPBIN=<dumpbin.exe>]
#         -P RuntimeDlls.cmake
#
# DLLs found in SEARCH_DIRS are copied next to EXE; nothing else in those
# directories is. Windows system DLLs are left out. Any other DLL that is found
# neither next to EXE, in the system directories, nor in SEARCH_DIRS is an
# error, so calling this without SEARCH_DIRS checks that a package is complete.
cmake_minimum_required(VERSION 3.20)

if(NOT EXISTS "${EXE}")
    message(FATAL_ERROR "RuntimeDlls: executable not found: '${EXE}'")
endif()
get_filename_component(exe_dir "${EXE}" DIRECTORY)

if(DUMPBIN AND EXISTS "${DUMPBIN}")
    set(CMAKE_GET_RUNTIME_DEPENDENCIES_PLATFORM "windows+pe")
    set(CMAKE_GET_RUNTIME_DEPENDENCIES_TOOL "dumpbin")
    set(CMAKE_GET_RUNTIME_DEPENDENCIES_COMMAND "${DUMPBIN}")
endif()

file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${EXE}"
    DIRECTORIES ${SEARCH_DIRS}
    RESOLVED_DEPENDENCIES_VAR resolved
    UNRESOLVED_DEPENDENCIES_VAR unresolved
    PRE_EXCLUDE_REGEXES "^api-ms-" "^ext-ms-"
    POST_EXCLUDE_REGEXES "[Ss][Yy][Ss][Tt][Ee][Mm]32[/\\\\]")

if(unresolved)
    message(FATAL_ERROR "RuntimeDlls: unresolved DLLs for ${EXE}: ${unresolved}")
endif()

# A dependency may resolve to an earlier copy next to EXE, so take the file from
# SEARCH_DIRS whenever it is there: a changed library then replaces the copy.
foreach(dll ${resolved})
    get_filename_component(name "${dll}" NAME)
    foreach(dir ${SEARCH_DIRS})
        if(EXISTS "${dir}/${name}")
            file(COPY_FILE "${dir}/${name}" "${exe_dir}/${name}" ONLY_IF_DIFFERENT)
            break()
        endif()
    endforeach()
endforeach()
