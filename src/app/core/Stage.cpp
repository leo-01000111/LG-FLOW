#include "core/Stage.hpp"

#include "core/SettingsTable.hpp"

QString stageName(Stage stage)
{
    switch (stage)
    {
    case Stage::GEOMETRY:
        return "Geometry";
    case Stage::PHYSICS:
        return "Physics";
    case Stage::SOLVE:
        return "Solve";
    case Stage::RESULTS:
        break;
    }
    return "Results";
}

Stage stageOf(const SettingObject& object)
{
    if (object.group == "Geometry and mesh")
        return Stage::GEOMETRY;
    if (object.group == "Solution")
        return Stage::SOLVE;
    if (object.group == "Results")
        return Stage::RESULTS;
    return Stage::PHYSICS;  // the fluid and the sides
}
