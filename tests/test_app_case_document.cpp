#include "core/CaseDocument.hpp"
#include "core/Stage.hpp"
#include "mesh/ShapeMesher.hpp"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace
{
const QString CAVITY = QString(LGFLOW_SOURCE_DIR) + "/cases/lid_driven_cavity/case.cfg";

CaseDocument cavity()
{
    CaseDocument document;
    document.load(CAVITY);
    return document;
}
}  // namespace

TEST(CaseDocument, Value_ShippedCavity_ReadsFileAliasAndDefaults)
{
    const CaseDocument document = cavity();
    EXPECT_EQ(document.value("mesh.Nx"), "64");
    EXPECT_EQ(document.value("bc.top.value_x"), "1.0");  // written as bc.top.value
    EXPECT_EQ(document.value("solver.alpha_u"), "0.7");  // not in the file
    EXPECT_EQ(document.maxIterations(), 5000);
    EXPECT_EQ(document.value("=re"), "100");
    EXPECT_TRUE(document.problems().empty());
    EXPECT_EQ(document.objectName(*std::ranges::find(SettingsTable::objects(), QString("top"), &SettingObject::id)), "Lid");
}

TEST(CaseDocument, SetValue_BackToLoaded_RemovesTheEdit)
{
    CaseDocument document = cavity();
    document.setValue("solver.nu", "0.002");
    EXPECT_TRUE(document.isEdited("solver.nu"));
    document.setValue("solver.nu", "0.0100");  // the same number as 0.01
    EXPECT_FALSE(document.hasEdits());
    document.setValue("solver.nu", "0.002");
    document.reset("solver.nu");
    EXPECT_EQ(document.value("solver.nu"), "0.01");
}

TEST(CaseDocument, Save_EditedCase_RoundTripsAndKeepsComments)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    CaseDocument document = cavity();
    document.setValue("mesh.Nx", "32");
    document.setValue("bc.top.value_x", "2");
    document.setValue("solver.convection_scheme", "van_leer");  // new key
    const QString path = dir.filePath("copy.cfg");
    document.save(path);
    EXPECT_FALSE(document.hasEdits());

    CaseDocument again;
    again.load(path);
    EXPECT_EQ(again.value("mesh.Nx"), "32");
    EXPECT_EQ(again.value("bc.top.value_x"), "2");
    EXPECT_EQ(again.value("solver.convection_scheme"), "van_leer");
    EXPECT_EQ(again.value("case.title"), cavity().value("case.title"));
    EXPECT_NE(again.toText().find("Ghia et al. (1982)"), std::string::npos);
    EXPECT_EQ(again.toText().find("bc.top.value "), std::string::npos);
    EXPECT_NEAR(again.toConfig().get<double>("bc.top.value_x"), 2.0, 0.0);
    EXPECT_EQ(again.toConfig().get<int>("output.vtk_interval"), 100);
}

TEST(CaseDocument, ToText_NoEdits_LeavesTheFileAsItWas)
{
    QFile file(CAVITY);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    QByteArray original = file.readAll();
    original.replace("\r\n", "\n");
    EXPECT_EQ(cavity().toText(), original.toStdString());
}

TEST(CaseDocument, Problems_BadValues_AreListedUntilFixed)
{
    CaseDocument document = cavity();
    document.setValue("solver.alpha_u", "1.5");
    document.setValue("bc.top.type", "PARABOLIC_INLET");
    ASSERT_EQ(document.problems().size(), 2u);
    EXPECT_EQ(document.problems()[0].setting->key, "bc.top.type");
    document.reset("solver.alpha_u");
    document.reset("bc.top.type");
    EXPECT_TRUE(document.problems().empty());
}

TEST(CaseDocument, IsVisible_BoundaryType_DecidesTheValueFields)
{
    CaseDocument document = cavity();
    const Setting& vx = *SettingsTable::find("bc.left.value_x");
    const Setting& vy = *SettingsTable::find("bc.left.value_y");
    EXPECT_TRUE(document.isVisible(vy));
    document.setValue("bc.left.type", "PARABOLIC_INLET");
    EXPECT_TRUE(document.isVisible(vx));
    EXPECT_FALSE(document.isVisible(vy));
    EXPECT_EQ(document.label(vx), "Mean speed");
    document.setValue("bc.left.type", "OUTLET");
    EXPECT_FALSE(document.isVisible(vx));
}

TEST(CaseDocument, ToConfig_JunkInAnIgnoredField_IsNotPassedOn)
{
    CaseDocument document = cavity();
    document.setValue("bc.left.value_x", "abc");
    document.setValue("bc.left.type", "OUTLET");
    EXPECT_TRUE(document.problems().empty());
    EXPECT_FALSE(document.toConfig().has("bc.left.value_x"));
}

TEST(CaseDocument, Load_MalformedOrMissingFile_Throws)
{
    CaseDocument document;
    EXPECT_THROW(document.load("no/such/file.cfg"), std::runtime_error);
}

TEST(CaseDocument, Problem_ShapeSettings_AreCheckedTogether)
{
    CaseDocument document;
    EXPECT_TRUE(document.shapeOutline().empty());
    EXPECT_FALSE(document.isVisible(*SettingsTable::find("shape.width")));
    EXPECT_FALSE(document.isVisible(*SettingsTable::find("solver.time_scheme")));

    document.setValue("shape.type", "circle");
    EXPECT_EQ(document.value("shape.x"), "0.5");  // middle of the 1 m domain
    EXPECT_TRUE(document.isVisible(*SettingsTable::find("shape.width")));
    EXPECT_FALSE(document.isVisible(*SettingsTable::find("shape.height")));
    EXPECT_FALSE(document.isVisible(*SettingsTable::find("solver.max_cfl_conv")));
    EXPECT_EQ(document.shapeOutline().size(), 96u);
    EXPECT_EQ(document.problem(*SettingsTable::find("shape.type")).isEmpty(),
              ShapeMesher::isAvailable());

    document.setValue("solver.convection_scheme", "van_leer");
    EXPECT_FALSE(document.problem(*SettingsTable::find("solver.convection_scheme")).isEmpty());
    document.setValue("solver.convection_scheme", "linear_upwind");
    EXPECT_TRUE(document.problem(*SettingsTable::find("solver.convection_scheme")).isEmpty());

    document.setValue("bc.left.type", "INLET");
    document.setValue("bc.left.value_x", "1");
    EXPECT_EQ(document.value("=re"), "20");  // 1 m/s, 0.2 m, 0.01 m2/s
    EXPECT_FALSE(document.section().reference);

    document.setValue("shape.x", "0.05");  // sticks out of the domain
    EXPECT_FALSE(document.problem(*SettingsTable::find("shape.type")).isEmpty());
    EXPECT_TRUE(document.shapeOutline().empty());
}

TEST(CaseDocument, Step_InTheCorner_HasNoProblemAndNoRefinement)
{
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/step/case.cfg");
    EXPECT_TRUE(document.blockingProblems().empty());
    EXPECT_FALSE(document.isVisible(*SettingsTable::find("shape.refinement")));
    const auto outline = document.shapeOutline();
    ASSERT_EQ(outline.size(), 4u);
    EXPECT_NEAR((outline[2] - Eigen::Vector2d(0.22, 0.01)).norm(), 0.0, 1e-12);
    EXPECT_NEAR(document.value("=re").toDouble(), 230.0, 0.5);

    document.setValue("shape.y", "0.015");  // in the middle of the left side
    EXPECT_TRUE(document.blockingProblems().empty());
    document.setValue("shape.x", "0.35");  // away from all sides
    EXPECT_TRUE(document.isVisible(*SettingsTable::find("shape.refinement")));
}

TEST(CaseDocument, Heat_WallConditions_FollowTheKeysPresent)
{
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/heated_cavity/case_ra1e5.cfg");
    EXPECT_TRUE(document.hasHeat());
    EXPECT_TRUE(document.blockingProblems().empty());
    EXPECT_NEAR(document.value("=ra").toDouble(), 1e5, 500.0);
    EXPECT_EQ(document.value("=pr"), "0.7101");
    EXPECT_EQ(document.value("bc.left.thermal"), "temperature");
    EXPECT_EQ(document.value("bc.top.thermal"), "insulated");
    EXPECT_TRUE(document.isVisible(*SettingsTable::find("bc.left.temperature")));
    EXPECT_FALSE(document.isVisible(*SettingsTable::find("bc.left.heat_flux")));
    EXPECT_FALSE(document.isVisible(*SettingsTable::find("bc.top.temperature")));
    EXPECT_FALSE(document.section().reference);

    // Both walls heated: a steady run then has no answer.
    document.setValue("bc.left.thermal", "heat_flux");
    document.setValue("bc.right.thermal", "insulated");
    ASSERT_EQ(document.blockingProblems().size(), 1u);
    EXPECT_EQ(document.blockingProblems()[0].setting->key, "heat.enabled");

    document.setValue("heat.enabled", "false");
    EXPECT_FALSE(document.isVisible(*SettingsTable::find("heat.conductivity")));
    EXPECT_FALSE(document.isVisible(*SettingsTable::find("bc.left.thermal")));
}

TEST(CaseDocument, Turbulence_WithHeat_IsAProblem)
{
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/flat_plate/case.cfg");
    EXPECT_TRUE(document.isTurbulent());
    EXPECT_TRUE(document.blockingProblems().empty());
    EXPECT_TRUE(document.isVisible(*SettingsTable::find("mesh.wall_cell")));

    document.setValue("solver.turbulence", "laminar");
    EXPECT_FALSE(document.isVisible(*SettingsTable::find("turbulence.inlet_ratio")));

    document.setValue("solver.turbulence", "SA");
    document.setValue("solver.time_scheme", "bdf2");
    ASSERT_EQ(document.blockingProblems().size(), 1u);
    EXPECT_EQ(document.blockingProblems()[0].setting->key, "solver.turbulence");
}

TEST(CaseDocument, Dimensions_3D_ShowsTheThirdDirectionAndHidesWhatIsMissing)
{
    CaseDocument document = cavity();
    const auto visible = [&](const char* key) {
        return document.isVisible(*SettingsTable::find(key));
    };
    EXPECT_FALSE(visible("mesh.Nz"));
    EXPECT_FALSE(visible("bc.back.type"));
    EXPECT_FALSE(visible("bc.top.value_z"));
    EXPECT_FALSE(visible("bc.back.thermal"));

    document.setValue("mesh.dimensions", "3");
    EXPECT_TRUE(document.is3D());
    EXPECT_TRUE(visible("mesh.Nz"));
    EXPECT_TRUE(visible("bc.back.type"));
    EXPECT_TRUE(visible("bc.top.value_z"));
    EXPECT_TRUE(visible("heat.enabled"));
    EXPECT_TRUE(visible("shape.type"));
    EXPECT_TRUE(visible("solver.turbulence"));
    EXPECT_TRUE(visible("mesh.wall_cell"));

    for (const char* side : {"back", "front"})
        document.setValue(QString("bc.%1.type").arg(side), "PARABOLIC_INLET");
    EXPECT_FALSE(document.problem(*SettingsTable::find("bc.back.type")).isEmpty());
    for (const char* side : {"back", "front"})
        document.setValue(QString("bc.%1.type").arg(side), "WALL");
    EXPECT_TRUE(document.problem(*SettingsTable::find("bc.back.type")).isEmpty());
    document.setValue("bc.top.value_z", "1");
    EXPECT_NEAR(document.largestBoundarySpeed(), std::sqrt(2.0), 1e-12);
}

TEST(CaseDocument, Heat_In3D_ReachesEverySideAndTheThirdDirection)
{
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/heated_cube/case_ra1e5.cfg");
    EXPECT_TRUE(document.problems().empty());
    EXPECT_NEAR(document.value("=ra").toDouble() / 1e5, 1.0, 0.01);
    EXPECT_TRUE(document.isVisible(*SettingsTable::find("heat.gravity_z")));
    // The same temperatures on the back and the front.
    for (const char* side : {"left", "right"})
        document.setValue(QString("bc.%1.thermal").arg(side), "insulated");
    EXPECT_FALSE(document.problems().empty());
    document.setValue("bc.back.thermal", "temperature");
    document.setValue("bc.back.temperature", "298.15");
    document.setValue("bc.front.thermal", "temperature");
    document.setValue("bc.front.temperature", "288.15");
    EXPECT_TRUE(document.problems().empty());
    EXPECT_NEAR(document.value("=ra").toDouble() / 1e5, 1.0, 0.01);
    document.setValue("mesh.dimensions", "2");
    EXPECT_FALSE(document.isVisible(*SettingsTable::find("heat.gravity_z")));
}

TEST(CaseDocument, Load_ShippedCube_HasNoProblems)
{
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/cube_cavity/case.cfg");
    EXPECT_TRUE(document.is3D());
    EXPECT_TRUE(document.problems().empty());
    EXPECT_EQ(document.value("=re"), "100");
}

TEST(CaseDocument, MeshFile_ShippedSphere_BringsItsSides)
{
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/sphere/case_re100.cfg");
    EXPECT_TRUE(document.problems().empty());
    EXPECT_TRUE(document.usesMeshFile());
    EXPECT_GT(document.meshFileCells(), 1000);
    EXPECT_EQ(document.value("=cells").toInt(), document.meshFileCells());
    EXPECT_NE(document.surface(), nullptr);
    EXPECT_NEAR(document.value("=re").toDouble(), 100.0, 1e-9);

    QStringList shown;
    for (const SettingObject& object : document.objects())
        if (document.isShown(object) && !object.side.isEmpty())
            shown << object.side;
    shown.sort();
    EXPECT_EQ(shown, (QStringList{"inlet", "outlet", "sides", "sphere", "symmetry"}));

    const Setting* speed = document.find("bc.inlet.value_x");
    ASSERT_NE(speed, nullptr);
    EXPECT_TRUE(document.isVisible(*speed));
    EXPECT_FALSE(document.isVisible(*document.find("mesh.Nx")));
    document.setValue("bc.inlet.value_x", "2");
    EXPECT_NEAR(document.largestBoundarySpeed(), 2.0, 1e-12);
    document.setValue("bc.sphere.type", "");
    ASSERT_EQ(document.problems().size(), 1u);
    EXPECT_EQ(document.problems().front().setting->key, "bc.sphere.type");
    // The solver finds the mesh beside the case.
    EXPECT_TRUE(QFile::exists(
        QString::fromStdString(document.toConfig().get<std::string>("mesh.file"))));
}

TEST(CaseDocument, MeshFile_MissingOrUnreadable_IsAProblem)
{
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/sphere/case_re100.cfg");
    const Setting& file = *document.find("mesh.file");
    document.setValue("mesh.file", "nothing.msh");
    EXPECT_FALSE(document.problem(file).isEmpty());
    EXPECT_EQ(document.surface(), nullptr);
    document.setValue("mesh.file", "sphere.geo");
    EXPECT_FALSE(document.problem(file).isEmpty());
    document.setValue("mesh.file", "");  // a box
    EXPECT_FALSE(document.usesMeshFile());
    EXPECT_TRUE(document.isVisible(*document.find("mesh.Nx")));
    EXPECT_EQ(document.find("bc.sphere.type"), nullptr);
    document.reset("mesh.file");
    EXPECT_TRUE(document.problems().empty());
}

TEST(CaseDocument, Reynolds_TiltedAerofoil_UsesTheChord)
{
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/airfoil/case.cfg");
    EXPECT_NEAR(document.value("=re").toDouble() / 1e6, 1.0, 0.001);
    document.setValue("shape.angle", "-8");
    EXPECT_NEAR(document.value("=re").toDouble() / 1e6, 1.0, 0.001);
    EXPECT_LT(document.characteristicSize(), 0.25);  // its height
}

TEST(CaseDocument, StlShape_ShippedDoughnut_IsPartOfTheSurface)
{
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/doughnut/case.cfg");
    ASSERT_NE(document.surface(), nullptr);
    const auto* body = document.surface()->find("shape");
    ASSERT_NE(body, nullptr);
    EXPECT_EQ(body->kind, VolumeSurface::Kind::BODY);
    EXPECT_EQ(document.surface()->sides().size(), 7u);
    EXPECT_NEAR(document.value("=re").toDouble(), 136.0, 1.0);
    EXPECT_TRUE(document.isVisible(*document.find("shape.angle_x")));
    EXPECT_TRUE(document.offers(*document.find("shape.type"), "stl"));
    EXPECT_FALSE(document.offers(*document.find("shape.type"), "circle"));
    if (ShapeMesher::isAvailable())
    {
        EXPECT_TRUE(document.problems().empty());
    }

    const auto middle = [&] {
        const auto box = document.surface()->bodyBox();
        return box ? 0.5 * (box->first.x() + box->second.x()) : 0.0;
    };
    EXPECT_NEAR(middle(), 2.5, 1e-9);
    document.setValue("shape.x", "3.5");
    EXPECT_NEAR(middle(), 3.5, 1e-9);
}

TEST(CaseDocument, StlShape_UnusableSettings_AreProblems)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/doughnut/case.cfg");
    const Setting& type = *document.find("shape.type");
    document.setValue("shape.scale", "1");  // half a kilometre wide
    EXPECT_TRUE(document.problem(type).contains("inside the domain")) << document.problem(type).toStdString();
    document.setValue("shape.scale", "0.001");
    document.setValue("shape.file", "nothing.stl");
    EXPECT_TRUE(document.problem(type).contains("cannot be opened"));
    document.setValue("shape.type", "circle");
    EXPECT_TRUE(document.problem(type).contains("STL"));
    document.setValue("shape.type", "stl");
    document.setValue("mesh.dimensions", "2");
    EXPECT_FALSE(document.problem(type).isEmpty());
}

TEST(CaseDocument, StlShape_FolderWithAnyLetters_IsFound)
{
    QTemporaryDir dir;
    const QString folder = dir.filePath(QString::fromUtf8("Łódź 風"));
    ASSERT_TRUE(QDir().mkpath(folder));
    const QString cases = QString(LGFLOW_SOURCE_DIR) + "/cases/doughnut/";
    ASSERT_TRUE(QFile::copy(cases + "case.cfg", folder + "/case.lgflow"));
    ASSERT_TRUE(QFile::copy(cases + "doughnut.stl", folder + "/doughnut.stl"));
    CaseDocument document;
    document.load(folder + "/case.lgflow");
    ASSERT_NE(document.surface(), nullptr);
    EXPECT_NE(document.surface()->find("shape"), nullptr);
}

// The promise in the README: a newer version opens the case files of an older one. The files are
// copies from that release and must stay as they are.
TEST(CaseDocument, Load_CasesOfRelease080_StillWork)
{
    const QString folder = QString(LGFLOW_SOURCE_DIR) + "/tests/data/v0.8.0/cases";
    int           files  = 0;
    for (QDirIterator found(folder, {"*.cfg"}, QDir::Files, QDirIterator::Subdirectories);
         found.hasNext(); ++files)
    {
        const QString path = found.next();
        SCOPED_TRACE(path.toStdString());
        CaseDocument document;
        ASSERT_NO_THROW(document.load(path));
        for (const auto& problem : document.problems())
            ADD_FAILURE() << problem.setting->key.toStdString() << ": " << problem.message.toStdString();
        EXPECT_FALSE(document.hasEdits());
        // Every setting in the file still has a meaning. The app leaves some to `lgflow`: limits of
        // the validation programs, sides of 2D mesh files, and the short name of a lid's speed.
        const QRegularExpression elsewhere(
            "^(validation\\..*|bc\\.(inlet|outlet|wall_top|wall_bottom|shape)\\..*|bc\\.top\\.value)$");
        QFile text(path);
        ASSERT_TRUE(text.open(QIODevice::ReadOnly | QIODevice::Text));
        while (!text.atEnd())
        {
            const QString line = QString::fromUtf8(text.readLine()).section('#', 0, 0).trimmed();
            const QString key  = line.section('=', 0, 0).trimmed();
            if (!key.isEmpty() && !elsewhere.match(key).hasMatch())
            {
                EXPECT_NE(document.find(key), nullptr) << key.toStdString();
            }
        }
    }
    EXPECT_EQ(files, 16);
}

TEST(CaseDocument, MeshFile_ShippedChannel_RunsIn2D)
{
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/channel_unstruct/case.cfg");
    EXPECT_TRUE(document.problems().empty());
    EXPECT_FALSE(document.is3D());
    EXPECT_TRUE(document.usesMeshFile());
    ASSERT_NE(document.planeMesh(), nullptr);
    EXPECT_EQ(document.surface(), nullptr);
    EXPECT_NEAR(document.width(), 1.0, 1e-9);
    EXPECT_NEAR(document.height(), 0.5, 1e-9);
    EXPECT_EQ(document.value("=cells").toInt(), document.meshFileCells());
    EXPECT_NEAR(document.value("=re").toDouble(), 50.0, 1e-9);
    EXPECT_NEAR(document.section().position, 0.5, 1e-9);
    EXPECT_FALSE(document.isVisible(*document.find("mesh.Nx")));

    // The sides of the rectangle take the conditions of the patches along them.
    const BoundarySet sides = document.boundaries();
    EXPECT_EQ(sides[static_cast<std::size_t>(Side::LEFT)].type, BoundaryType::INLET);
    EXPECT_EQ(sides[static_cast<std::size_t>(Side::RIGHT)].type, BoundaryType::OUTLET);
    EXPECT_EQ(sides[static_cast<std::size_t>(Side::TOP)].type, BoundaryType::WALL);

    // As in the solver, a shape comes before the file.
    document.setValue("shape.type", "circle");
    EXPECT_FALSE(document.usesMeshFile());
    EXPECT_EQ(document.planeMesh(), nullptr);
    document.reset("shape.type");
    document.setValue("bc.inlet.type", "");
    ASSERT_EQ(document.problems().size(), 1u);
    EXPECT_EQ(document.problems().front().setting->key, "bc.inlet.type");
}

TEST(CaseDocument, PressureInlet_OnASide_AsksForAPressureAndNoSpeed)
{
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/channel_flow/case.cfg");
    const auto visible = [&](const char* key) {
        return document.isVisible(*SettingsTable::find(key));
    };
    EXPECT_FALSE(visible("solver.time_scheme"));  // only the unstructured solver has it
    EXPECT_FALSE(visible("bc.left.pressure"));
    EXPECT_TRUE(visible("bc.right.pressure"));
    EXPECT_FALSE(visible("bc.top.pressure"));
    document.setValue("bc.left.type", "PRESSURE_INLET");
    document.setValue("bc.left.pressure", "8");
    EXPECT_TRUE(visible("solver.time_scheme"));
    EXPECT_TRUE(visible("bc.left.pressure"));
    EXPECT_FALSE(visible("bc.left.value_x"));
    EXPECT_EQ(document.label(*SettingsTable::find("bc.left.pressure")), "Total pressure");
    const double rho = document.value("solver.rho").toDouble();
    EXPECT_NEAR(document.largestBoundarySpeed(), std::sqrt(16.0 / rho), 1e-9);
    EXPECT_NEAR(document.boundaries()[0].pressure, 8.0, 1e-12);
}

TEST(CaseDocument, Sketch_AsMeshFile_ShowsItsSides)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    const QTemporaryDir folder;
    const auto          write = [&](const char* name, const char* text) {
        QFile file(folder.filePath(name));
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write(text);
    };
    write("half.sketch", "sketch 1\npoint p1 1 0\npoint p2 -1 0\narc c1 p0 p1 p2 dome\n"
                         "line c2 p2 p1 floor\n");
    write("case.cfg", "mesh.file = half.sketch\nbc.dome.type = WALL\nbc.floor.type = WALL\n");
    CaseDocument document;
    document.load(folder.filePath("case.cfg"));
    ASSERT_TRUE(document.planeMesh());
    EXPECT_TRUE(document.usesDrawing());
    EXPECT_EQ(document.planeMesh()->patches().size(), 2U);
}

TEST(CaseDocument, Drawing_WithARotor_ShowsItsWallsAndCells)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/fan/case.cfg");
    const auto visible = [&](const char* key) {
        return document.isVisible(*SettingsTable::find(key));
    };
    for (const Problem& p : document.problems())
        ADD_FAILURE() << p.setting->key.toStdString() << ": " << p.message.toStdString();
    EXPECT_TRUE(document.hasRotor());
    for (const char* key : {"rotor.radius", "rotor.cell", "mesh.cell", "mesh.wall_cell"})
        EXPECT_TRUE(visible(key)) << key;
    EXPECT_FALSE(visible("mesh.Nx"));
    ASSERT_TRUE(document.planeMesh());
    EXPECT_EQ(document.planeMesh()->patches().size(), 4U);  // inlet, outlet, housing and blades
    for (const char* key : {"bc.inlet.pressure", "bc.outlet.pressure", "bc.blade.type"})
        EXPECT_NE(document.find(key), nullptr) << key;
    EXPECT_NEAR(document.width(), 0.68, 1e-3);
    const int cells = document.meshFileCells();
    document.setValue("rotor.cell", "0.005");
    EXPECT_GT(document.meshFileCells(), 2 * cells);

    // Half-typed values leave the walls where they are.
    document.setValue("rotor.radius", "0.1");
    EXPECT_FALSE(document.problem(*SettingsTable::find("rotor.radius")).isEmpty());
    ASSERT_TRUE(document.planeMesh());
    EXPECT_EQ(document.planeMesh()->patches().size(), 4U);
    document.setValue("rotor.radius", "0.21");
    EXPECT_TRUE(document.problems().empty());
    document.setValue("solver.time_scheme", "bdf2");
    EXPECT_FALSE(document.problem(*SettingsTable::find("rotor.speed")).isEmpty());
}

TEST(CaseDocument, Summary_CavityCase_SaysWhatIsSet)
{
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/lid_driven_cavity/case.cfg");
    const auto summary = [&](const QString& id) {
        for (const SettingObject& object : document.objects())
            if (object.id == id)
                return document.summary(object);
        return QString();
    };
    EXPECT_EQ(summary("domain"), "1.0 by 1.0 m");
    EXPECT_EQ(summary("mesh"), "64 by 64 cells");
    EXPECT_EQ(summary("top"), "Moving wall, 1 m/s");
    EXPECT_EQ(summary("left"), "Wall");
    EXPECT_EQ(summary("heat"), "Off");
    document.setValue("bc.left.type", "PRESSURE_INLET");
    document.setValue("bc.left.pressure", "4");
    EXPECT_EQ(summary("left"), "Pressure inlet, 4 Pa");
    document.setValue("shape.type", "circle");
    document.setValue("shape.width", "0.3");
    EXPECT_EQ(summary("shape"), "Circle, 0.3 m");
}

TEST(CaseDocument, StageOf_EveryObject_FollowsTheOrderOfWork)
{
    Stage last = Stage::GEOMETRY;
    for (const SettingObject& object : SettingsTable::objects())
    {
        EXPECT_GE(indexOf(stageOf(object)), indexOf(last)) << object.id.toStdString();
        last = stageOf(object);
    }
    EXPECT_EQ(last, Stage::RESULTS);
}

TEST(CaseDocument, FineRegion_ChosenShape_ShowsItsFieldsAndMakesMoreCells)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/fan/case.cfg");
    const auto visible = [&](const QString& key) {
        const Setting* setting = document.find("mesh.region." + key);
        return setting && document.isVisible(*setting);
    };
    EXPECT_TRUE(visible("1.shape"));
    EXPECT_FALSE(visible("1.width"));
    EXPECT_FALSE(visible("2.shape"));
    EXPECT_TRUE(document.guides("mesh").empty());
    const int cells = document.value("=cells").toInt();
    document.setValue("mesh.region.1.shape", "box");
    EXPECT_TRUE(visible("1.width"));
    EXPECT_FALSE(visible("1.radius"));
    EXPECT_TRUE(visible("2.shape"));
    EXPECT_TRUE(document.problems().empty());
    EXPECT_GT(document.value("=cells").toInt(), 1.1 * cells);
    // The drawing reaches from x = -0.4 to 0.28 and from y = -0.37 to 0.33.
    EXPECT_NEAR(document.value("mesh.region.1.x").toDouble(), -0.06, 1e-3);
    ASSERT_EQ(document.guides("mesh").size(), 1U);
    EXPECT_NEAR(document.guides("mesh")[0].box.width(), 0.34, 1e-3);
    EXPECT_NEAR(document.guides("mesh")[0].box.center().x(), 0.34, 1e-3);
    document.setValue("mesh.region.1.width", "-1");
    EXPECT_FALSE(document.problems().empty());
    // The rotor shows its zone, whose axis is 0.4 m from the left.
    ASSERT_EQ(document.guides("rotor").size(), 2U);
    EXPECT_TRUE(document.guides("rotor")[0].round);
    EXPECT_NEAR(document.guides("rotor")[0].box.center().x(), 0.4, 1e-3);
}

TEST(CaseDocument, Profile_PipeExpansion_CountsAsItsSpeed)
{
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/expansion/case.cfg");
    EXPECT_TRUE(document.isDriven());
    EXPECT_NEAR(document.largestBoundarySpeed(), 5.63, 0.01);
    const auto objects = document.objects();
    const auto inlet   = std::ranges::find(objects, QString("inlet"), &SettingObject::side);
    ASSERT_NE(inlet, objects.end());
    EXPECT_EQ(document.summary(*inlet), "Inlet, inlet.csv");
    EXPECT_FALSE(document.isVisible(*document.find("bc.inlet.value_x")));
    EXPECT_TRUE(document.problem(*document.find("bc.inlet.profile")).isEmpty());
    EXPECT_TRUE(document.toConfig().get<std::string>("bc.inlet.profile").ends_with(
        "expansion/inlet.csv"));

    document.setValue("bc.inlet.profile", "missing.csv");
    EXPECT_FALSE(document.problem(*document.find("bc.inlet.profile")).isEmpty());
    document.setValue("bc.inlet.profile", "");
    EXPECT_FALSE(document.isDriven());
}

TEST(CaseDocument, Section_DividedBySpeed_KnowsTheUnitOfEachQuantity)
{
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/expansion/case.cfg");
    EXPECT_NEAR(document.section().divisor, 0.0, 1e-12);
    document.setValue("section.speed", "2");
    EXPECT_NEAR(document.section().divisor, 2.0, 1e-12);
    document.setValue("section.quantity", "along");
    EXPECT_NEAR(document.section().divisor, 2.0, 1e-12);
    EXPECT_EQ(sectionField(document.section()), FieldKind::V);
    document.setValue("section.quantity", "energy");
    EXPECT_NEAR(document.section().divisor, 4.0, 1e-12);
    document.setValue("section.quantity", "friction");
    EXPECT_NEAR(document.section().divisor, 0.5 * 998.2 * 4.0, 1e-9);
    document.setValue("section.axis", "horizontal");
    EXPECT_NEAR(document.section().fileStart, -0.05, 1e-9);
}

TEST(CaseDocument, Sheets_DeltaWing_AreSidesThatCanBeFans)
{
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/delta_wing/case.cfg");
    const auto shown = [&](const char* key) {
        const Setting* setting = document.find(key);
        return setting && document.isVisible(*setting);
    };
    EXPECT_TRUE(document.problems().empty());
    EXPECT_TRUE(document.hasFreeMesh());
    EXPECT_TRUE(document.value("=cells").startsWith("about "));
    EXPECT_TRUE(document.value("=cells").endsWith(",000"));
    EXPECT_TRUE(shown("bc.fan.pressure_jump"));
    EXPECT_FALSE(shown("bc.fan.value_x"));
    EXPECT_FALSE(shown("bc.wing.pressure_jump"));
    EXPECT_TRUE(shown("sheet.3.file"));  // for one more
    EXPECT_FALSE(shown("sheet.3.name"));
    EXPECT_FALSE(shown("sheet.4.file"));
    EXPECT_TRUE(shown("mesh.region.1.z"));
    const Setting& fan = *document.find("bc.fan.type");
    EXPECT_TRUE(document.offers(fan, "FAN"));
    EXPECT_FALSE(document.offers(fan, "INLET"));
    EXPECT_FALSE(document.offers(*document.find("bc.left.type"), "FAN"));
    EXPECT_TRUE(document.toConfig().get<std::string>("sheet.1.file").ends_with(
        "delta_wing/wing.draw"));

    // Both are in the picture, where the wing is as long as it is tilted.
    const auto surface = document.surface();
    ASSERT_TRUE(surface);
    ASSERT_TRUE(surface->find("wing"));
    ASSERT_TRUE(surface->find("fan"));
    EXPECT_NEAR(surface->characteristicSize(), 0.5 * std::cos(std::numbers::pi / 6.0), 1e-6);

    document.setValue("bc.fan.curve", "fan_curve.csv");
    EXPECT_FALSE(shown("bc.fan.pressure_jump"));
    EXPECT_TRUE(document.problems().empty());
    EXPECT_TRUE(document.toConfig().get<std::string>("bc.fan.curve").ends_with(
        "delta_wing/fan_curve.csv"));
    document.setValue("bc.fan.curve", "wing.draw");
    EXPECT_FALSE(document.problem(*document.find("bc.fan.curve")).isEmpty());
    document.setValue("bc.fan.curve", "");
    EXPECT_TRUE(shown("bc.fan.pressure_jump"));

    document.setValue("bc.fan.type", "WALL");
    EXPECT_FALSE(shown("bc.fan.pressure_jump"));
    EXPECT_FALSE(shown("bc.fan.curve"));
    document.setValue("sheet.2.file", "missing.draw");
    EXPECT_FALSE(document.problem(*document.find("sheet.2.file")).isEmpty());
    document.setValue("sheet.2.file", "");
    EXPECT_FALSE(shown("bc.fan.type"));
    EXPECT_TRUE(document.problems().empty());
}

TEST(CaseDocument, Sheets_WithASolid_StandInTheSameBox)
{
    const QString cases = QString(LGFLOW_SOURCE_DIR) + "/cases";
    CaseDocument  document;
    document.load(cases + "/delta_wing/case.cfg");
    document.setValue("shape.type", "stl");
    document.setValue("shape.file", cases + "/doughnut/doughnut.stl");
    document.setValue("shape.scale", "0.001");
    document.setValue("shape.x", "4");
    EXPECT_TRUE(document.problems().empty());
    EXPECT_TRUE(document.isVisible(*document.find("mesh.wall_cell")));
    const auto surface = document.surface();
    ASSERT_TRUE(surface);
    EXPECT_TRUE(surface->find("shape"));
    EXPECT_TRUE(surface->find("wing"));

    document.setValue("shape.scale", "0.0001");  // the wing goes through it
    document.setValue("shape.x", "2.6");
    document.setValue("shape.y", "0.742");
    document.setValue("shape.z", "0.11");
    EXPECT_FALSE(document.problem(*document.find("shape.type")).isEmpty());
}

TEST(CaseDocument, BlockingProblems_MeshThatRefinesItself_OnlyInSteadyPlaneFlow)
{
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/cylinder/case_re20.cfg");
    const auto shown = [&](const char* key) {
        const Setting* setting = document.find(key);
        return setting && document.isVisible(*setting);
    };
    EXPECT_TRUE(shown("mesh.adapt"));
    EXPECT_FALSE(shown("mesh.adapt_by"));
    document.setValue("mesh.adapt", "true");
    EXPECT_TRUE(shown("mesh.adapt_by"));
    EXPECT_TRUE(document.blockingProblems().empty());
    document.setValue("mesh.adapt_by", "temperature");  // without heat
    EXPECT_FALSE(document.blockingProblems().empty());
    document.setValue("mesh.adapt_by", "auto");
    document.setValue("solver.time_scheme", "bdf2");
    EXPECT_FALSE(document.blockingProblems().empty());
    EXPECT_TRUE(shown("mesh.adapt"));  // to turn it off
    document.setValue("mesh.adapt", "false");
    EXPECT_FALSE(shown("mesh.adapt"));
    EXPECT_TRUE(document.blockingProblems().empty());
}

TEST(CaseDocument, IsVisible_GasIn3D_ShowsWhatTheCompressibleSolverReads)
{
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/sphere/case_mach2.cfg");
    ASSERT_TRUE(document.isCompressible());
    ASSERT_TRUE(document.is3D());
    const auto shown = [&](const char* key) {
        const Setting* setting = document.find(key);
        return setting && document.isVisible(*setting);
    };
    for (const char* key : {"solver.compressible", "gas.gamma", "solver.cfl", "bc.inlet.temperature",
                            "bc.inlet.pressure", "bc.inlet.value_z", "bc.outlet.pressure", "mesh.adapt", "=steepest"})
        EXPECT_TRUE(shown(key)) << key;
    for (const char* key : {"solver.rho", "solver.nu", "solver.alpha_u", "mesh.axis", "heat.enabled"})
        EXPECT_FALSE(shown(key)) << key;
    EXPECT_TRUE(document.blockingProblems().empty());
    document.setValue("solver.compressible", "false");
    EXPECT_TRUE(shown("solver.compressible"));
    EXPECT_TRUE(shown("solver.rho"));
    EXPECT_FALSE(shown("mesh.adapt"));
}

TEST(CaseDocument, IsVisible_Gas_ShowsWhatTheCompressibleSolverReads)
{
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/nozzle/case.cfg");
    ASSERT_TRUE(document.isCompressible());
    const auto shown = [&](const char* key) {
        const Setting* setting = document.find(key);
        return setting && document.isVisible(*setting);
    };
    for (const char* key : {"gas.gamma", "solver.cfl", "bc.inlet.temperature", "bc.outlet.pressure"})
        EXPECT_TRUE(shown(key)) << key;
    for (const char* key : {"solver.rho", "solver.nu", "solver.alpha_u", "heat.enabled", "rotor.speed",
                            "bc.outlet.temperature"})
        EXPECT_FALSE(shown(key)) << key;
    EXPECT_TRUE(document.blockingProblems().empty());
    // sqrt(2 cp T (1 - (p / p0)^(2/7))) for 0.7369 atm out of 0.9 atm at 300 K.
    EXPECT_NEAR(document.largestBoundarySpeed(), 183.0, 0.5);
    for (const SettingObject& object : document.objects())
        if (object.id == "fluid")
        {
            EXPECT_EQ(document.summary(object), "Gas, 287.05 J/(kg·K)");
        }

    EXPECT_TRUE(shown("mesh.adapt"));
    EXPECT_FALSE(shown("mesh.adapt_refine"));
    document.setValue("mesh.adapt", "true");
    EXPECT_TRUE(shown("mesh.adapt_refine"));
    document.setValue("mesh.adapt_coarsen", "3");
    EXPECT_FALSE(document.blockingProblems().empty());
    document.setValue("mesh.adapt_coarsen", "0.5");
    EXPECT_TRUE(document.blockingProblems().empty());

    document.setValue("mesh.adapt_by", "temperature");
    EXPECT_TRUE(document.blockingProblems().empty());

    EXPECT_TRUE(shown("bc.wall.thermal"));
    EXPECT_FALSE(shown("bc.wall.temperature"));
    document.setValue("bc.wall.thermal", "temperature");
    EXPECT_TRUE(shown("bc.wall.temperature"));
    document.setValue("bc.wall.temperature", "0");
    EXPECT_FALSE(document.blockingProblems().empty());
    document.setValue("bc.wall.temperature", "400");
    EXPECT_TRUE(document.blockingProblems().empty());
    const auto summary = [&](const char* id) {
        for (const SettingObject& object : document.objects())
            if (object.id == id)
                return document.summary(object);
        return QString("no such object");
    };
    EXPECT_EQ(summary("patch:wall"), "Wall, 400 K");
    EXPECT_EQ(summary("relaxation"), "0.7 for turbulence");
    document.setValue("bc.wall.thermal", "heat_flux");
    EXPECT_TRUE(shown("bc.wall.heat_flux"));
    EXPECT_FALSE(shown("bc.wall.temperature"));
    document.setValue("bc.wall.thermal", "insulated");
    EXPECT_FALSE(shown("solver.dt"));
    EXPECT_FALSE(shown("bc.outlet.sound"));
    document.setValue("solver.time_scheme", "bdf2");
    EXPECT_TRUE(shown("solver.dt"));
    EXPECT_TRUE(shown("bc.outlet.sound"));
    EXPECT_FALSE(shown("bc.inlet.sound"));
    EXPECT_FALSE(document.blockingProblems().empty());  // the mesh still refines itself
    document.setValue("mesh.adapt", "false");
    EXPECT_TRUE(document.blockingProblems().empty());  // turbulence works in time here
    document.setValue("solver.time_scheme", "steady");

    document.setValue("bc.outlet.pressure", "0");
    EXPECT_FALSE(document.blockingProblems().empty());
    document.setValue("bc.outlet.pressure", "74666");
    document.setValue("solver.turbulence", "KE");
    EXPECT_FALSE(document.blockingProblems().empty());
}

TEST(CaseDocument, ThinLines_VentilatedBox_AreSidesThatCanBeFans)
{
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/ventilated_box/case.cfg");
    const auto shown = [&](const char* key) {
        const Setting* setting = document.find(key);
        return setting && document.isVisible(*setting);
    };
    EXPECT_TRUE(document.problems().empty());
    EXPECT_TRUE(shown("bc.fan.curve"));
    EXPECT_FALSE(shown("bc.fan.pressure_jump"));
    EXPECT_FALSE(shown("bc.plate.curve"));
    EXPECT_TRUE(document.offers(*document.find("bc.fan.type"), "WALL"));
    EXPECT_FALSE(document.offers(*document.find("bc.fan.type"), "INLET"));
    EXPECT_FALSE(document.offers(*document.find("bc.box.type"), "FAN"));
    EXPECT_TRUE(document.isDriven());
    EXPECT_TRUE(document.toConfig().get<std::string>("bc.fan.curve").ends_with(
        "ventilated_box/fan_curve.csv"));

    document.setValue("bc.fan.curve", "");
    EXPECT_TRUE(shown("bc.fan.pressure_jump"));
    document.setValue("bc.fan.type", "WALL");  // which closes the duct
    EXPECT_FALSE(document.problems().empty());
    document.setValue("bc.fan.type", "FAN");
    EXPECT_TRUE(document.problems().empty());
}
