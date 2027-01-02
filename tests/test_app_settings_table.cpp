// Every row of the app's settings table must mean something to the solver.
#include "core/SettingsTable.hpp"
#include "io/VTKWriter.hpp"
#include "solver/CompressibleSolver.hpp"
#include "solver/NavierStokesSolver.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"
#include "utils/KnownKeys.hpp"

#include <gtest/gtest.h>

namespace
{
/// Keys of the unstructured solver, which runs the cases with a shape, heat or turbulence.
bool onlyUnstructured(const Setting& s)
{
    return s.objectId == "shape" || s.objectId == "rotor" || s.key == "mesh.cell" || s.objectId == "heat" || s.section == "Heat"
           || s.key == "solver.time_scheme" || s.key == "solver.alpha_t"
           || s.key == "mesh.wall_cell" || s.key.startsWith("turbulence.") || s.key == "mesh.axis"
           || s.key.endsWith(".profile");
}

/// Keys that only a 3D case has.
bool only3D(const Setting& s)
{
    return s.key == "mesh.dimensions" || s.key == "mesh.Lz" || s.key == "mesh.Nz"
           || s.objectId == "back" || s.objectId == "front" || s.key.endsWith(".value_z")
           || s.key.endsWith(".curve")
           || s.key == "heat.gravity_z";
}

/// Keys read by the NavierStokesSolver constructor or initialize().
bool readBySolver(const Setting& s)
{
    return !s.view && !s.key.startsWith("mesh.region.") && !s.key.startsWith("sheet.")
           && s.type != SettingType::DERIVED && s.key != "case.title"
           && s.key != "output.dir" && s.key != "solver.max_iter" && !onlyUnstructured(s) && !only3D(s);
}

/// A config that reaches every key: a wall on each side.
Config walls()
{
    Config config;
    for (const char* side : {"left", "right", "bottom", "top"})
        config.set<std::string>(std::string("bc.") + side + ".type", "WALL");
    return config;
}

void constructBox(const Config& config)
{
    VolumeNavierStokesSolver solver(config);
    solver.initialize();
}

Config wallsOfABox()
{
    Config config = walls();
    config.set("mesh.dimensions", 3);
    config.set<std::string>("bc.back.type", "WALL");
    config.set<std::string>("bc.front.type", "WALL");
    for (const char* axis : {"x", "y", "z"})
        config.set(std::string("mesh.N") + axis, 4);
    return config;
}

void construct(const Config& config)
{
    if (CompressibleSolver::isNeeded(config))
    {
        CompressibleSolver{config};
        return;
    }
    if (MeshAdaption::isEnabled(config))
    {
        UnstructuredNavierStokesSolver{config};
        return;
    }
    NavierStokesSolver solver(config);
    solver.initialize();
}
}  // namespace

TEST(SettingsTable, Settings_EveryDefaultAndChoice_IsAcceptedByTheSolver)
{
    for (const Setting& s : SettingsTable::settings())
    {
        if (s.type == SettingType::DERIVED)
            continue;
        std::vector<QString> values{s.defaultValue};
        for (const Choice& c : s.choices)
            values.push_back(c.value);
        for (const QString& value : values)
        {
            if (value.isEmpty())
                continue;  // an empty value means the key is left out
            Config config = walls();
            config.set<std::string>(s.key.toStdString(), value.toStdString());
            if (only3D(s))
            {
                Config box = wallsOfABox();
                if (s.key != "mesh.dimensions")
                    box.set<std::string>(s.key.toStdString(), value.toStdString());
                if (value == "PARABOLIC_INLET")
                    EXPECT_THROW(constructBox(box), std::invalid_argument);
                else
                    EXPECT_NO_THROW(constructBox(box)) << s.key.toStdString();
                EXPECT_TRUE(SettingsTable::validate(s, value).isEmpty()) << s.key.toStdString();
                continue;
            }
            if (onlyUnstructured(s) || value == "linear_upwind" || value == "PRESSURE_INLET" || value == "SA" || value == "SST"
                || value == "KE")
            {
                EXPECT_NO_THROW(UnstructuredNavierStokesSolver{config}) << s.key.toStdString();
                EXPECT_TRUE(SettingsTable::validate(s, value).isEmpty()) << s.key.toStdString();
                continue;
            }
            // A parabolic inlet is only allowed on the left and right.
            if (value == "PARABOLIC_INLET" && (s.objectId == "top" || s.objectId == "bottom"))
                EXPECT_THROW(construct(config), std::invalid_argument);
            else
                EXPECT_NO_THROW(construct(config)) << s.key.toStdString() << "=" << value.toStdString();
            EXPECT_TRUE(SettingsTable::validate(s, value).isEmpty()) << s.key.toStdString();
        }
    }
}

TEST(SettingsTable, Settings_EveryKey_IsKnown)
{
    Config config;
    for (const Setting& s : SettingsTable::settings())
        if (s.type != SettingType::DERIVED)
            config.set<std::string>(s.key.toStdString(), "1");
    for (const UnknownKey& unknown : unknownKeys(config))
        ADD_FAILURE() << unknown.key;
}

TEST(SettingsTable, Settings_ValueOutsideRange_IsRejectedByTableAndSolver)
{
    for (const Setting& s : SettingsTable::settings())
    {
        // Text is free and the face velocities accept any number.
        const bool constrained = readBySolver(s) && s.type != SettingType::TEXT
                                 && (!s.key.startsWith("bc.") || s.key.endsWith(".type"));
        if (!constrained)
            continue;
        const QString bad = s.type == SettingType::CHOICE ? QString("bogus") : QString("-1");
        EXPECT_FALSE(SettingsTable::validate(s, bad).isEmpty()) << s.key.toStdString();
        Config config = walls();
        config.set<std::string>(s.key.toStdString(), bad.toStdString());
        if (s.key.startsWith("gas.") || s.key == "solver.cfl")
            config.set<std::string>("solver.compressible", "true");
        if (s.key.startsWith("mesh.adapt_"))
            config.set<std::string>("mesh.adapt", "true");
        EXPECT_ANY_THROW(construct(config)) << s.key.toStdString();
    }
}

TEST(SettingsTable, Settings_Defaults_MatchTheSolverDefaults)
{
    Config bare;
    bare.set<std::string>("bc.top.type", "WALL");
    bare.set<std::string>("bc.top.value_x", "1");
    Config spelled = bare;
    for (const Setting& s : SettingsTable::settings())
        if (s.type != SettingType::DERIVED && !s.defaultValue.isEmpty()
            && !spelled.has(s.key.toStdString()))
            spelled.set<std::string>(s.key.toStdString(), s.defaultValue.toStdString());

    NavierStokesSolver a(bare);
    NavierStokesSolver b(spelled);
    a.initialize();
    b.initialize();
    for (int k = 0; k < 10; ++k)
    {
        a.step(0.01);  // solver.dt default
        b.step(0.01);
    }
    EXPECT_NEAR(a.velocityResidual(), b.velocityResidual(), 0.0);
    for (int c = 0; c < a.velocity().size(); ++c)
        EXPECT_NEAR((a.velocity()[c] - b.velocity()[c]).norm(), 0.0, 0.0);
    EXPECT_NEAR(SettingsTable::find("solver.dt")->defaultValue.toDouble(), 0.01, 0.0);
}

TEST(SettingsTable, Validate_TextThatIsNotANumber_ExplainsWhatToEnter)
{
    const Setting& nx = *SettingsTable::find("mesh.Nx");
    EXPECT_FALSE(SettingsTable::validate(nx, "1e3").isEmpty());
    EXPECT_FALSE(SettingsTable::validate(nx, "").isEmpty());
    EXPECT_FALSE(SettingsTable::validate(nx, "0").isEmpty());
    const Setting& dt = *SettingsTable::find("solver.dt");
    EXPECT_FALSE(SettingsTable::validate(dt, "nan").isEmpty());
    EXPECT_FALSE(SettingsTable::validate(dt, "0,5").isEmpty());
    EXPECT_TRUE(SettingsTable::validate(dt, "1e-3").isEmpty());
    EXPECT_EQ(SettingsTable::find("solver.nothing"), nullptr);
}
