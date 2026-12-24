# Qt 6 desktop app. Added by the top-level file only when Qt6 Widgets is found.

set(CMAKE_AUTOMOC ON)

# Logic without widgets, so that the tests can link it.
add_library(lgflow_app_core STATIC
    core/CaseDocument.cpp
    core/CaseDocument.hpp
    core/FlowGrid.cpp
    core/FlowGrid.hpp
    core/Palette.cpp
    core/Palette.hpp
    core/SettingsTable.cpp
    core/SettingsTable.hpp
    core/SolverWorker.cpp
    core/SolverWorker.hpp
)
target_include_directories(lgflow_app_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(lgflow_app_core PUBLIC flowcore_lib Qt6::Core Qt6::Gui)
