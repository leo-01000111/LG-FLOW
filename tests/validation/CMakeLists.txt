find_package(GTest REQUIRED)

add_executable(lgflow_validation_tests
    test_ghia_re100.cpp
)

target_include_directories(lgflow_validation_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(lgflow_validation_tests PRIVATE
    flowcore_lib
    GTest::GTest
    GTest::Main
)

# Copy runtime DLLs (gtest.dll, gtest_main.dll) next to the exe on Windows.
# Must happen before gtest_discover_tests tries to launch the binary.
if(WIN32)
    add_custom_command(TARGET lgflow_validation_tests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_RUNTIME_DLLS:lgflow_validation_tests>
            $<TARGET_FILE_DIR:lgflow_validation_tests>
        COMMAND_EXPAND_LISTS
    )
endif()

# Use add_test (not gtest_discover_tests) so CMake does not launch the exe at
# build time — the DLL copy above only completes at the end of the build step.
# WORKING_DIRECTORY ensures cases/ and output/ resolve relative to FlowCore/.
add_test(
    NAME GhiaRe100
    COMMAND lgflow_validation_tests
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
# Labelled "validation" but not "slow": under 2 min in Release, too slow for
# a Debug build with sanitizers, so Debug CI jobs skip it with -LE validation.
set_tests_properties(GhiaRe100 PROPERTIES TIMEOUT 120 LABELS "validation")

# ── Ghia Re=1000 cavity (64x64 upwind, ~35 s) ─────────────────────────────────
# Runs the validation executable itself: exit code 2 when a threshold in
# case_validate_re1000.cfg is exceeded, 1 on a fatal error.
add_test(
    NAME GhiaRe1000
    COMMAND lgflow_validate_lid cases/lid_driven_cavity/case_validate_re1000.cfg 20000
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(GhiaRe1000 PROPERTIES TIMEOUT 900 LABELS "slow;validation")

# ── Ghia Re=1000 cavity (64x64 van Leer TVD, ~1 min) ─────────────────────────
# Same mesh and solver settings as GhiaRe1000, thresholds set for van Leer.
add_test(
    NAME GhiaRe1000VanLeer
    COMMAND lgflow_validate_lid cases/lid_driven_cavity/case_validate_re1000_van_leer.cfg 20000
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(GhiaRe1000VanLeer PROPERTIES TIMEOUT 900 LABELS "slow;validation")

# ── Poiseuille channel refinement study (separate executable) ────────────────
# Kept separate from the Ghia executable so it can be run, filtered and timed
# on its own. Time budget: environment variable LGFLOW_VALIDATION_BUDGET_S
# (default 1800 s). TIMEOUT leaves 600 s headroom for the last level; raising
# the budget above that also needs `ctest --timeout <s>`.
add_executable(lgflow_poiseuille_validation
    test_poiseuille_channel.cpp
)

target_link_libraries(lgflow_poiseuille_validation PRIVATE
    flowcore_lib
    GTest::GTest
    GTest::Main
)

# std::getenv is portable C++; silence MSVC's "unsafe CRT function" warning,
# which /WX would otherwise turn into an error.
if(MSVC)
    target_compile_definitions(lgflow_poiseuille_validation PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

if(WIN32)
    add_custom_command(TARGET lgflow_poiseuille_validation POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_RUNTIME_DLLS:lgflow_poiseuille_validation>
            $<TARGET_FILE_DIR:lgflow_poiseuille_validation>
        COMMAND_EXPAND_LISTS
    )
endif()

add_test(
    NAME PoiseuilleChannel
    COMMAND lgflow_poiseuille_validation
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(PoiseuilleChannel PROPERTIES TIMEOUT 2400 LABELS "slow;validation")

# ── Manufactured-solution order-of-accuracy study (separate executable) ──────
# Roache (2002), J. Fluids Eng. 124(1). Central, van Leer and upwind,
# 16/32/64 cells.
add_executable(lgflow_mms_validation
    test_manufactured_solution.cpp
)

target_link_libraries(lgflow_mms_validation PRIVATE
    flowcore_lib
    GTest::GTest
    GTest::Main
)

if(WIN32)
    add_custom_command(TARGET lgflow_mms_validation POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_RUNTIME_DLLS:lgflow_mms_validation>
            $<TARGET_FILE_DIR:lgflow_mms_validation>
        COMMAND_EXPAND_LISTS
    )
endif()

add_test(
    NAME ManufacturedSolution
    COMMAND lgflow_mms_validation
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(ManufacturedSolution PROPERTIES TIMEOUT 900 LABELS "slow;validation")

# ── Unstructured solver: Poiseuille channel, and the DFG cylinder benchmarks 2D-1 and 2D-2 ──
add_executable(lgflow_unstructured_validation
    test_blunt_sphere.cpp test_cylinder.cpp test_delta_wing.cpp test_fan.cpp test_flat_plate.cpp test_heated_cavity.cpp test_heated_cube.cpp test_naca0012.cpp test_nozzle.cpp test_bump.cpp test_bump3d.cpp test_cube_cavity.cpp test_sphere.cpp test_expansion.cpp test_sphere_axis.cpp test_square_duct.cpp test_step.cpp test_unstructured_channel.cpp)
target_link_libraries(lgflow_unstructured_validation PRIVATE
    flowcore_lib GTest::GTest GTest::Main)
if(WIN32)
    add_custom_command(TARGET lgflow_unstructured_validation POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_RUNTIME_DLLS:lgflow_unstructured_validation>
            $<TARGET_FILE_DIR:lgflow_unstructured_validation>
        COMMAND_EXPAND_LISTS)
endif()
add_test(NAME CylinderRe20 COMMAND lgflow_unstructured_validation --gtest_filter=CylinderRe20.*)
add_test(NAME CylinderRe100 COMMAND lgflow_unstructured_validation --gtest_filter=CylinderRe100.*)
add_test(NAME UnstructuredChannel
    COMMAND lgflow_unstructured_validation --gtest_filter=UnstructuredChannel.*)
add_test(NAME HeatedCavity COMMAND lgflow_unstructured_validation --gtest_filter=HeatedCavity.*)
add_test(NAME FlatPlate COMMAND lgflow_unstructured_validation --gtest_filter=FlatPlate.*)
add_test(NAME Naca0012 COMMAND lgflow_unstructured_validation --gtest_filter=Naca0012.*)
set_tests_properties(Naca0012 PROPERTIES TIMEOUT 3600 LABELS "slow;validation")
add_test(NAME Bump COMMAND lgflow_unstructured_validation --gtest_filter=Bump.*)
set_tests_properties(Bump PROPERTIES TIMEOUT 3600 LABELS "slow;validation")
add_test(NAME Bump3D COMMAND lgflow_unstructured_validation --gtest_filter=Bump3D.*)
set_tests_properties(Bump3D PROPERTIES TIMEOUT 3600 LABELS "slow;validation")
add_test(NAME CubeCavity COMMAND lgflow_unstructured_validation --gtest_filter=CubeCavity.*)
set_tests_properties(CubeCavity PROPERTIES TIMEOUT 3600 LABELS "slow;validation")
add_test(NAME HeatedCube COMMAND lgflow_unstructured_validation --gtest_filter=HeatedCube.*)
set_tests_properties(HeatedCube PROPERTIES TIMEOUT 3600 LABELS "slow;validation")
add_test(NAME SquareDuct COMMAND lgflow_unstructured_validation --gtest_filter=SquareDuct.*)
set_tests_properties(SquareDuct PROPERTIES TIMEOUT 3600 LABELS "slow;validation")
add_test(NAME Sphere COMMAND lgflow_unstructured_validation --gtest_filter=Sphere.*
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_tests_properties(Sphere PROPERTIES TIMEOUT 1200 LABELS "slow;validation")
add_test(NAME AxisymmetricSphere
    COMMAND lgflow_unstructured_validation --gtest_filter=AxisymmetricSphere.*)
set_tests_properties(AxisymmetricSphere PROPERTIES TIMEOUT 1200 LABELS "slow;validation")
add_test(NAME Expansion COMMAND lgflow_unstructured_validation --gtest_filter=Expansion.*
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_tests_properties(Expansion PROPERTIES TIMEOUT 3600 LABELS "slow;validation")
add_test(NAME CompressibleFlatPlate
    COMMAND lgflow_unstructured_validation --gtest_filter=CompressibleFlatPlate.*)
set_tests_properties(CompressibleFlatPlate PROPERTIES TIMEOUT 1800 LABELS "slow;validation")
add_test(NAME BluntSphere COMMAND lgflow_unstructured_validation --gtest_filter=BluntSphere.*)
set_tests_properties(BluntSphere PROPERTIES TIMEOUT 1200 LABELS "slow;validation")
add_test(NAME NozzleShock COMMAND lgflow_unstructured_validation --gtest_filter=NozzleShock.*
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_tests_properties(NozzleShock PROPERTIES TIMEOUT 1800 LABELS "slow;validation")
add_test(NAME DeltaWing COMMAND lgflow_unstructured_validation --gtest_filter=DeltaWing.*:FanDisc.*
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_tests_properties(DeltaWing PROPERTIES TIMEOUT 3600 LABELS "slow;validation")
add_test(NAME FanWheel COMMAND lgflow_unstructured_validation --gtest_filter=FanWheel.*)
set_tests_properties(FanWheel PROPERTIES TIMEOUT 1800 LABELS "slow;validation")
add_test(NAME Step COMMAND lgflow_unstructured_validation --gtest_filter=Step.*)
set_tests_properties(Step PROPERTIES TIMEOUT 1800 LABELS "slow;validation")
add_test(NAME HeatedCavityBlock
    COMMAND lgflow_unstructured_validation --gtest_filter=HeatedCavityBlock.*)
set_tests_properties(CylinderRe20 CylinderRe100 FlatPlate HeatedCavity HeatedCavityBlock UnstructuredChannel PROPERTIES TIMEOUT 1200 LABELS "slow;validation")
