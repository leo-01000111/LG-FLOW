# Qt 6 desktop app. Added by the top-level file only when Qt6 Widgets is found.

set(CMAKE_AUTOMOC ON)

# Logic without widgets, so that the tests can link it.
add_library(lgflow_app_core STATIC
    core/CaseDocument.cpp
    core/CaseDocument.hpp
    core/ConsoleCommand.cpp
    core/ConsoleCommand.hpp
    core/LogTap.cpp
    core/LogTap.hpp
    core/ResultExport.cpp
    core/ResultExport.hpp
    core/Release.cpp
    core/Release.hpp
    core/RunRecord.hpp
    core/EditHistory.cpp
    core/EditHistory.hpp
    core/FlowGrid.cpp
    core/ShapeRaster.cpp
    core/FlowGrid.hpp
    core/Palette.cpp
    core/Palette.hpp
    core/Section.cpp
    core/Section.hpp
    core/SettingsTable.cpp
    core/SettingsTable.hpp
    core/SolverWorker.cpp
    core/SolverWorker.hpp
)
target_include_directories(lgflow_app_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# The reference tables are embedded, as SelfCheck does it: the CSVs stay the only copy.
foreach(re 100 1000)
    set(csv ${PROJECT_SOURCE_DIR}/cases/lid_driven_cavity/ghia1982_re${re}.csv)
    file(READ ${csv} LGFLOW_GHIA_RE${re}_CSV)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${csv})
endforeach()
configure_file(core/GhiaData.hpp.in ${CMAKE_CURRENT_BINARY_DIR}/generated/GhiaData.hpp @ONLY)
target_include_directories(lgflow_app_core PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(lgflow_app_core PUBLIC flowcore_lib Qt6::Core Qt6::Gui)

# The window, apart from main(), so that the tests can drive it.
add_library(lgflow_app_ui STATIC
    ui/BottomPane.cpp
    ui/BottomPane.hpp
    ui/CaseTree.cpp
    ui/CaseTree.hpp
    ui/CentrePane.cpp
    ui/CentrePane.hpp
    ui/CommandPalette.cpp
    ui/CommandPalette.hpp
    ui/ConsoleView.cpp
    ui/ConsoleView.hpp
    ui/MainWindowCommands.cpp
    ui/MainWindowRun.cpp
    ui/SectionPlot.cpp
    ui/SectionPlot.hpp
    ui/Widgets.cpp
    ui/Widgets.hpp
    ui/FlowView.cpp
    ui/FlowView.hpp
    ui/MainWindow.cpp
    ui/MainWindow.hpp
    ui/PreferencesDialog.cpp
    ui/PreferencesDialog.hpp
    ui/ResidualPlot.cpp
    ui/ResidualPlot.hpp
    ui/SettingsForm.cpp
    ui/SettingsForm.hpp
    ui/Style.cpp
    ui/Style.hpp
    ui/Updater.cpp
    ui/Updater.hpp
    ui/WindowFrame.cpp
    ui/WindowFrame.hpp
)
target_link_libraries(lgflow_app_ui PUBLIC lgflow_app_core Qt6::Widgets Qt6::Network)
if(WIN32)
    target_link_libraries(lgflow_app_ui PRIVATE dwmapi shell32 user32)
endif()

add_executable(lgflow_app WIN32 ui/main.cpp)
if(WIN32)
    # Icon and version shown by Explorer, the taskbar and the installer.
    configure_file(lgflow_app.rc.in ${CMAKE_CURRENT_BINARY_DIR}/lgflow_app.rc @ONLY)
    target_sources(lgflow_app PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/lgflow_app.rc)
endif()
# Beside lgflow and lgflow_ui.
set_target_properties(lgflow_app PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})
# Lets the exe find cases/ when started from another directory.
target_compile_definitions(lgflow_app PRIVATE LGFLOW_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
                           LGFLOW_VERSION="${PROJECT_VERSION}")
target_link_libraries(lgflow_app PRIVATE lgflow_app_ui)

qt_add_resources(lgflow_app lgflow_fonts
    PREFIX "/"
    FILES
        fonts/AtkinsonHyperlegibleMono-Bold.ttf
        fonts/AtkinsonHyperlegibleMono-Regular.ttf
        fonts/AtkinsonHyperlegibleNext-Bold.ttf
        fonts/AtkinsonHyperlegibleNext-Regular.ttf
)

# Copy the Qt DLLs and plugins next to the exe so it starts from Explorer.
if(WIN32 AND TARGET Qt6::windeployqt)
    add_custom_command(TARGET lgflow_app POST_BUILD
        COMMAND ${CMAKE_COMMAND}
            "-DTOOL=$<TARGET_FILE:Qt6::windeployqt>"
            "-DEXE=$<TARGET_FILE:lgflow_app>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/DeployQt.cmake"
        COMMENT "Deploying Qt next to lgflow_app ($<CONFIG>)"
        VERBATIM)
endif()
