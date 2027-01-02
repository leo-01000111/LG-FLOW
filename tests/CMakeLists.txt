find_package(GTest REQUIRED)

add_executable(lgflow_tests
    test_mesh.cpp
    test_field.cpp
    test_discretization.cpp
    test_bc.cpp
    test_config.cpp
    test_known_keys.cpp
    test_logger.cpp
    test_solver_init.cpp
    test_pressure_solver.cpp
    test_solver_run.cpp
    test_solver_params.cpp
    test_vtk_writer.cpp
    test_checkpoint.cpp
    test_solver_convection.cpp
    test_solver_pressure_corrections.cpp
    test_momentum_solver.cpp
    test_rotating_zone.cpp
    test_wall_forces.cpp
    test_unstructured_mesh.cpp
    test_mesh_refinement.cpp
    test_volume_refinement.cpp
    test_volume_mesh.cpp
    test_unstructured_field.cpp
    test_unstructured_solver.cpp
    test_eddy_viscosity.cpp
    test_inlet_profile.cpp
    test_k_epsilon.cpp
    test_k_omega_sst.cpp
    test_wall_distance.cpp
    test_parallel.cpp
    test_face_system.cpp
    test_volume_turbulence.cpp
    test_algebraic_multigrid.cpp
    test_axisymmetric.cpp
    test_least_squares_gradient.cpp
    test_heat_transfer.cpp
    test_drawing_mesher.cpp
    test_sheet_mesher.cpp
    test_free_edge.cpp
    test_cell_order.cpp
    test_fans.cpp
    test_compressible.cpp
    test_sketch.cpp
    test_sketch_expression.cpp
    test_shape_mesher.cpp
    test_solid_mesher.cpp
    test_case_catalog.cpp
    test_cavity_centrelines.cpp
    test_self_check.cpp
)

target_link_libraries(lgflow_tests
    PRIVATE
        flowcore_lib
        GTest::GTest
        GTest::Main
)

target_compile_definitions(lgflow_tests PRIVATE LGFLOW_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
if(WIN32)
    add_custom_command(TARGET lgflow_tests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_RUNTIME_DLLS:lgflow_tests>
            $<TARGET_FILE_DIR:lgflow_tests>
        COMMAND_EXPAND_LISTS)
endif()

include(GoogleTest)
gtest_discover_tests(lgflow_tests)
# Reads cases/, so it only does something in the source directory.
add_test(NAME ShippedCases
    COMMAND lgflow_tests --gtest_filter=CaseCatalog.Scan_RealCasesDirectory_FindsRunnableCases
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

# The self-test shipped in the solver binary (exit code = failed checks).
add_test(NAME LgflowSelfCheck COMMAND lgflow --check)

# Qt app logic (only when the app is configured).
if(TARGET lgflow_app_core)
    add_executable(lgflow_app_tests
        test_app_main.cpp
        test_app_case_document.cpp
        test_app_console.cpp
        test_app_flow_grid.cpp
        test_app_frame_store.cpp
        test_app_case_sketch.cpp
        test_app_new_case.cpp
        test_app_plane_mesh.cpp
        test_app_run_advice.cpp
        test_app_run_report.cpp
        test_app_section.cpp
        test_app_volume_surface.cpp
        test_app_settings_table.cpp
        test_app_sketch_editor.cpp
        test_app_solver_worker.cpp
    )
    target_compile_definitions(lgflow_app_tests PRIVATE
        LGFLOW_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    target_link_libraries(lgflow_app_tests PRIVATE lgflow_app_core GTest::GTest)
    if(WIN32)
        add_custom_command(TARGET lgflow_app_tests POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_RUNTIME_DLLS:lgflow_app_tests>
                $<TARGET_FILE_DIR:lgflow_app_tests>
            COMMAND_EXPAND_LISTS)
    endif()
    gtest_discover_tests(lgflow_app_tests)

    # Clicks and key presses on the real window, without a screen.
    add_executable(lgflow_app_ui_tests test_app_window.cpp test_app_sketch.cpp test_app_updater.cpp)
    target_compile_definitions(lgflow_app_ui_tests PRIVATE
        LGFLOW_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    target_link_libraries(lgflow_app_ui_tests PRIVATE
        lgflow_app_ui Qt6::Test GTest::GTest)
    get_target_property(qt_core_dll Qt6::Core LOCATION)
    get_filename_component(qt_bin "${qt_core_dll}" DIRECTORY)
    if(WIN32)
        add_custom_command(TARGET lgflow_app_ui_tests POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_RUNTIME_DLLS:lgflow_app_ui_tests>
                $<TARGET_FILE_DIR:lgflow_app_ui_tests>
            COMMAND_EXPAND_LISTS)
    endif()
    add_test(NAME LgflowAppWindow COMMAND lgflow_app_ui_tests)
    # Waits for solver runs with a time limit, so it must not share the machine.
    set_tests_properties(LgflowAppWindow PROPERTIES RUN_SERIAL TRUE ENVIRONMENT
        "QT_QPA_PLATFORM=offscreen;QT_PLUGIN_PATH=${qt_bin}/../plugins")
endif()

add_subdirectory(validation)
