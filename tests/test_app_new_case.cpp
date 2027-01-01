#include "core/CaseDocument.hpp"
#include "core/NewCase.hpp"

#include <QDir>
#include <QFileInfo>
#include <QTemporaryDir>
#include <gtest/gtest.h>

TEST(NewCase, Create_Box_LoadsWithItsSettings)
{
    const QTemporaryDir folder;
    NewCase             wanted;
    wanted.name     = "Room #2: draught";
    wanted.shape    = NewCase::Shape::BOX;
    wanted.width    = 4.0;
    wanted.height   = 2.0;
    wanted.depth    = 1.0;
    wanted.fluid    = NewCase::Fluid::WATER;
    wanted.changing = true;
    ASSERT_TRUE(wanted.problem().isEmpty());
    const QString path = wanted.create(folder.path());
    EXPECT_EQ(QFileInfo(path).fileName(), "Room #2 draught.lgflow");
    CaseDocument document;
    document.load(path);
    EXPECT_TRUE(document.is3D());
    EXPECT_EQ(document.value("case.title"), "Room 2: draught");
    EXPECT_EQ(document.value("mesh.Nx").toInt(), 40);
    EXPECT_EQ(document.value("mesh.Nz").toInt(), 10);
    EXPECT_NEAR(document.value("solver.rho").toDouble(), 998.0, 1e-9);
    EXPECT_EQ(document.value("solver.time_scheme"), "bdf2");
    EXPECT_FALSE(document.blockingProblems().empty()) << "the sides are still to be set";
    // A second one of the same name does not replace the first.
    EXPECT_NE(QFileInfo(wanted.create(folder.path())).absolutePath(), QFileInfo(path).absolutePath());
}

TEST(NewCase, Create_Rectangle_NeedsOnlySomethingThatMovesTheFlow)
{
    const QTemporaryDir folder;
    NewCase             wanted;
    wanted.shape = NewCase::Shape::RECTANGLE;
    CaseDocument document;
    document.load(wanted.create(folder.path()));
    EXPECT_TRUE(document.blockingProblems().empty());
    EXPECT_FALSE(document.isDriven());
    document.setValue("bc.top.value_x", "0.1");
    EXPECT_TRUE(document.isDriven());
}

TEST(NewCase, Create_FastAir_CanRunAtOnce)
{
    const QTemporaryDir folder;
    for (const NewCase::Shape shape : {NewCase::Shape::RECTANGLE, NewCase::Shape::BOX})
        for (const bool turbulent : {false, true})
        {
            NewCase wanted;
            wanted.shape     = shape;
            wanted.fluid     = NewCase::Fluid::FAST_AIR;
            wanted.turbulent = turbulent;
            wanted.changing  = turbulent;
            EXPECT_TRUE(wanted.problem().isEmpty());
            EXPECT_FALSE(wanted.note().isEmpty());
            CaseDocument document;
            document.load(wanted.create(folder.path()));
            EXPECT_TRUE(document.isCompressible());
            EXPECT_TRUE(document.blockingProblems().empty());
            EXPECT_TRUE(document.isDriven());
            EXPECT_EQ(document.value("solver.turbulence"), turbulent ? "SST" : "laminar");
            if (wanted.changing)
            {
                EXPECT_LT(document.timeStep(), 1e-4);
            }
        }
}

TEST(NewCase, Problem_BadInput_SaysWhatIsWrong)
{
    NewCase wanted;
    wanted.name = " ..";
    EXPECT_FALSE(wanted.problem().isEmpty());
    wanted.name      = "con";
    wanted.turbulent = wanted.changing = true;
    EXPECT_FALSE(wanted.problem().isEmpty());
    wanted.changing = false;
    EXPECT_TRUE(wanted.problem().isEmpty());
    EXPECT_NE(wanted.fileName().toLower(), "con");
    wanted.width = 0.0;
    EXPECT_FALSE(wanted.problem().isEmpty());
    wanted.shape = NewCase::Shape::FILE;
    wanted.file  = "nowhere.msh";
    EXPECT_FALSE(wanted.problem().isEmpty());
}
