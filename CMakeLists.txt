cmake_minimum_required(VERSION 3.20)
project(LG-Flow VERSION 0.12.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(LGFLOW_NATIVE "Use every instruction of this processor (GCC/Clang Release); off for packages" ON)
option(LGFLOW_WERROR "Treat compiler warnings as errors (GCC/Clang; MSVC always uses /WX)" OFF)
# ── Compiler warnings and flags (per compiler ID) ────────────────────────────
#
# Each branch sets warnings-as-errors plus appropriate optimization flags.
# Sanitizers are gated to Debug builds on GCC/Clang only (MSVC has its own
# runtime checks and does not accept -fsanitize flags).
#
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(
        -Wall
        -Wextra
        -Wpedantic
        $<$<CONFIG:Release>:-O3>
        $<$<AND:$<CONFIG:Release>,$<BOOL:${LGFLOW_NATIVE}>>:-march=native>
        # AddressSanitizer + UBSan: only in Debug, GCC/Clang only
        $<$<CONFIG:Debug>:-fsanitize=address,undefined>
        # A report of UBSan ends the program, so that a test cannot pass with one.
        $<$<CONFIG:Debug>:-fno-sanitize-recover=undefined>
        $<$<CONFIG:Debug>:-fno-omit-frame-pointer>
    )
    add_link_options(
        $<$<CONFIG:Debug>:-fsanitize=address,undefined>
    )
    if(LGFLOW_WERROR)
        add_compile_options(-Werror)
    endif()
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    add_compile_options(
        /W4             # highest standard warning level
        /WX             # warnings as errors
        /utf-8          # source and execution charset UTF-8 (required for
                        # non-ASCII characters in comments/strings)
        /permissive-    # strict ISO C++ conformance mode
        /EHsc           # standard C++ exception model
        $<$<CONFIG:Release>:/O2>
        $<$<CONFIG:Release>:/GL>   # whole-program optimisation
    )
    add_link_options(
        $<$<CONFIG:Release>:/LTCG> # link-time code generation (pairs with /GL)
    )
else()
    message(WARNING
        "LG-Flow: unrecognised compiler '${CMAKE_CXX_COMPILER_ID}'. "
        "No compiler-specific flags applied. Build may succeed but "
        "warnings and sanitizers are not enabled.")
endif()

# ── Dependencies ─────────────────────────────────────────────────────────────
find_package(Eigen3 REQUIRED NO_MODULE)  # vcpkg installs 5.x; SameMajorVersion compat blocks "3.3" requests

# ── Source files ─────────────────────────────────────────────────────────────
set(FLOWCORE_SOURCES
    src/core/Mesh.cpp
    src/core/Field.cpp
    src/core/BoundaryCondition.cpp
    src/solver/NavierStokesSolver.cpp
    src/solver/MomentumSolver.cpp
    src/solver/PressureSolver.cpp
    src/solver/Discretization.cpp
    src/solver/WallDistance.cpp
    src/core/RotatingZone.cpp
    src/solver/WallForces.cpp
    src/mesh/UnstructuredMesh.cpp
    src/mesh/VolumeMesh.cpp
    src/mesh/BoxMesher.cpp
    src/mesh/RectangleMesher.cpp
    src/mesh/MeshRefinement.cpp
    src/mesh/VolumeRefinement.cpp
    src/mesh/VolumeQuality.cpp
    src/mesh/MeshAdaption.cpp
    src/mesh/DrawingMesher.cpp
    src/mesh/FineRegion.cpp
    src/sketch/Expression.cpp
    src/sketch/Sketch.cpp
    src/sketch/SketchSolver.cpp
    src/mesh/GmshPlane.cpp
    src/mesh/ShapeMesher.cpp
    src/mesh/Sheet.cpp
    src/mesh/SheetMesher.cpp
    src/mesh/SolidMesher.cpp
    src/mesh/SolidSkin.cpp
    src/mesh/CellOrder.cpp
    src/mesh/SolidSurface.cpp
    src/mesh/PlaneLayers.cpp
    src/mesh/WallLayers.cpp
    src/io/GmshReader.cpp
    src/solver/LeastSquaresGradient.cpp
    src/solver/EddyViscosity.cpp
    src/solver/AlgebraicMultigrid.cpp
    src/solver/BlockAlgebra.cpp
    src/solver/BlockSystem.cpp
    src/solver/CompressibleSolver.cpp
    src/solver/Gas.cpp
    src/mesh/CaseMesh.cpp
    src/solver/FaceSystem.cpp
    src/solver/InletProfile.cpp
    src/solver/FanCurve.cpp
    src/utils/Table.cpp
    src/solver/KEpsilon.cpp
    src/solver/KOmegaSst.cpp
    src/solver/TransportSolver.cpp
    src/solver/TurbulenceModel.cpp
    src/solver/FaceGeometry.cpp
    src/solver/FreeEdge.cpp
    src/solver/HeatTransfer.cpp
    src/solver/UnstructuredNavierStokesSolver.cpp
    src/io/VTKWriter.cpp
    src/io/Checkpoint.cpp
    src/io/RunFiles.cpp
    src/io/CaseCatalog.cpp
    src/utils/Interrupt.cpp
    src/utils/Logger.cpp
    src/utils/Config.cpp
    src/utils/KnownKeys.cpp
    src/utils/Parallel.cpp
    src/validate/CavityCentrelines.cpp
    src/validate/SelfCheck.cpp
)

# SA turbulence model: not yet validated, off by default.
# SelfCheck embeds the Ghia et al. (1982) Re=100 table so that lgflow --check
# needs no files; the CSV stays the only copy of the numbers.
set(LGFLOW_GHIA_CSV ${CMAKE_CURRENT_SOURCE_DIR}/cases/lid_driven_cavity/ghia1982_re100.csv)
file(READ ${LGFLOW_GHIA_CSV} LGFLOW_GHIA_RE100_CSV)
configure_file(src/validate/GhiaRe100Data.hpp.in
    ${CMAKE_CURRENT_BINARY_DIR}/generated/GhiaRe100Data.hpp @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${LGFLOW_GHIA_CSV})

# ── Library target (shared by solver executable and tests) ───────────────────
add_library(flowcore_lib STATIC ${FLOWCORE_SOURCES})

target_include_directories(flowcore_lib PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_include_directories(flowcore_lib PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR}/generated
)

# File names are UTF-8 in every program, as on other systems, so that a case in a folder with any
# letter in its name finds the files beside it. Needs Windows 10 1903; older ones ignore it.
if(MSVC)
    target_sources(flowcore_lib INTERFACE
        $<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:${CMAKE_CURRENT_SOURCE_DIR}/cmake/utf8.manifest>)
endif()

find_package(Threads REQUIRED)
target_link_libraries(flowcore_lib PUBLIC Eigen3::Eigen Threads::Threads)

# Gmsh is optional: without it, cases with a shape cannot be meshed.
# On Windows the CMake package of vcpkg tells debug and release apart. Elsewhere the library
# is linked directly: the package of Debian and Ubuntu also asks for the development files of
# everything Gmsh itself uses.
if(WIN32)
    find_package(gmsh CONFIG QUIET)
    if(TARGET gmsh::shared)
        set(LGFLOW_GMSH gmsh::shared)
    elseif(TARGET gmsh::lib)
        set(LGFLOW_GMSH gmsh::lib)
    endif()
else()
    find_library(GMSH_LIBRARY NAMES gmsh)
    find_path(GMSH_INCLUDE_DIR gmsh.h)
    if(GMSH_LIBRARY AND GMSH_INCLUDE_DIR)
        set(LGFLOW_GMSH ${GMSH_LIBRARY})
        target_include_directories(flowcore_lib SYSTEM PRIVATE ${GMSH_INCLUDE_DIR})
    endif()
endif()
if(LGFLOW_GMSH)
    message(STATUS "Gmsh found: ${LGFLOW_GMSH}")
    target_link_libraries(flowcore_lib PRIVATE ${LGFLOW_GMSH})
    target_compile_definitions(flowcore_lib PRIVATE LGFLOW_HAS_GMSH=1)
else()
    message(STATUS "Gmsh not found - cases with a shape cannot be meshed.")
endif()

# PUBLIC so every target sees the same class layouts as the library.
# ── Solver executable ─────────────────────────────────────────────────────────
add_executable(lgflow src/main.cpp)

target_link_libraries(lgflow PRIVATE flowcore_lib)

# ── Validation executable ─────────────────────────────────────────────────────
# Run from FlowCore/: lgflow_validate_lid [config] [max_iter]
add_executable(lgflow_validate_lid
    src/validate/lid_driven_cavity_validate.cpp)
target_link_libraries(lgflow_validate_lid PRIVATE flowcore_lib)

# ── Experimental validation executables (SA flat plate) ───
# ── GUI executable (SFML) ────────────────────────────────────────────────────
find_package(SFML 3 COMPONENTS Graphics Window System QUIET)
if(SFML_FOUND)
    add_executable(lgflow_ui src/ui/main_ui.cpp)
    target_include_directories(lgflow_ui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/ui)
    # Embed the source directory so the exe can locate cases/ at runtime
    # even when launched from an unrelated working directory.
    target_compile_definitions(lgflow_ui PRIVATE
        LGFLOW_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(lgflow_ui PRIVATE
        flowcore_lib
        SFML::Graphics
        SFML::Window
        SFML::System)
    # SFML 3 on Windows: copy next to the executable exactly the DLLs it loads.
    # $<TARGET_RUNTIME_DLLS> misses SFML's transitive dependencies (freetype and
    # its libraries), so cmake/RuntimeDlls.cmake walks the import tables. They
    # are searched for next to SFML's own DLL, which is the config-specific
    # vcpkg bin directory, with or without the vcpkg toolchain file.
    if(WIN32)
        set(lgflow_dumpbin "")
        if(MSVC)
            get_filename_component(lgflow_msvc_bin "${CMAKE_LINKER}" DIRECTORY)
            set(lgflow_dumpbin "${lgflow_msvc_bin}/dumpbin.exe")
        endif()
        add_custom_command(TARGET lgflow_ui POST_BUILD
            COMMAND ${CMAKE_COMMAND}
                "-DEXE=$<TARGET_FILE:lgflow_ui>"
                "-DSEARCH_DIRS=$<TARGET_FILE_DIR:SFML::Graphics>"
                "-DDUMPBIN=${lgflow_dumpbin}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/RuntimeDlls.cmake"
            COMMENT "Copying runtime DLLs ($<CONFIG>)"
            VERBATIM)
    endif()
    message(STATUS "LG-Flow: SFML UI target enabled (lgflow_ui)")
else()
    message(STATUS "LG-Flow: SFML not found — GUI target skipped")
endif()

# ── Desktop app (Qt 6 Widgets) ───────────────────────────────────────────────
# Point CMake at Qt with -DCMAKE_PREFIX_PATH=<Qt>/6.x/<compiler>.
find_package(Qt6 6.8 COMPONENTS Widgets Network Test QUIET)
if(Qt6_FOUND)
    add_subdirectory(src/app)
    message(STATUS "LG-Flow: Qt app target enabled (lgflow_app)")
else()
    message(STATUS "LG-Flow: Qt 6 not found — app target skipped")
endif()

# ── Tests ─────────────────────────────────────────────────────────────────────
enable_testing()
add_subdirectory(tests)
