#include "io/Checkpoint.hpp"
#include "io/RunFiles.hpp"
#include "solver/CompressibleSolver.hpp"
#include "solver/NavierStokesSolver.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace
{
/// A folder of its own for a test, removed at the end.
struct Folder
{
    explicit Folder(const std::string& name) : path(std::filesystem::temp_directory_path() / ("lgflow_restart_" + name))
    {
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path);
    }
    ~Folder()
    {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
    Folder(const Folder&)            = delete;
    Folder& operator=(const Folder&) = delete;
    std::filesystem::path path;
};

void set(Config& c, const std::map<std::string, std::string>& values)
{
    for (const auto& [key, value] : values)
        c.set(key, value);
}

Config box()
{
    Config c;
    set(c, {{"mesh.Nx", "12"}, {"mesh.Ny", "10"}, {"solver.nu", "0.01"}, {"solver.tolerance", "1e-14"},
            {"bc.left.type", "WALL"}, {"bc.right.type", "WALL"}, {"bc.bottom.type", "WALL"},
            {"bc.top.type", "WALL"}, {"bc.top.value_x", "1"}});
    return c;
}

Config heatedInTime()
{
    Config c = box();
    set(c, {{"heat.enabled", "true"}, {"solver.time_scheme", "bdf2"}, {"solver.dt", "0.02"},
            {"solver.tolerance", "1e-5"}, {"bc.left.temperature", "300"}, {"bc.right.temperature", "290"}});
    return c;
}

Config gasInTime()
{
    Config c;
    set(c, {{"mesh.Nx", "16"}, {"mesh.Ny", "8"}, {"solver.compressible", "true"}, {"solver.turbulence", "SST"},
            {"solver.time_scheme", "bdf2"}, {"solver.dt", "1e-4"}, {"solver.tolerance", "1e-4"},
            {"bc.left.type", "INLET"}, {"bc.left.value_x", "100"}, {"bc.left.temperature", "300"},
            {"bc.left.pressure", "100000"},
            {"bc.right.type", "OUTLET"}, {"bc.right.pressure", "100000"}, {"bc.right.sound", "leave"},
            {"bc.bottom.type", "WALL"}, {"bc.top.type", "SYMMETRY"}});
    return c;
}

/// What a run of `all` steps gives, and one that stops after `first`, is written, read and goes on.
template <typename Solver, typename Step>
std::pair<Checkpoint, Checkpoint> wholeAndStopped(const Config& config, int first, int all, const Step& step,
                                                  const std::filesystem::path& folder)
{
    Solver whole(config);
    whole.initialize();
    for (int k = 0; k < all; ++k)
        step(whole);
    {
        Solver stopped(config);
        stopped.initialize();
        for (int k = 0; k < first; ++k)
            step(stopped);
        stopped.save().write(folder / RESTART_FILE);
    }
    Solver again(config);
    again.initialize();
    again.resume(Checkpoint::read(folder / RESTART_FILE));
    EXPECT_EQ(again.steps(), first);
    for (int k = first; k < all; ++k)
        step(again);
    EXPECT_EQ(again.steps(), all);
    return {whole.save(), again.save()};
}

/// Largest difference of a list over its largest value.
double difference(const std::pair<Checkpoint, Checkpoint>& runs, const std::string& name, std::size_t length)
{
    const std::vector<double>& a = runs.first.list(name, length);
    const std::vector<double>& b = runs.second.list(name, length);
    double                     most = 0.0, largest = 1e-300;
    for (std::size_t k = 0; k < length; ++k)
    {
        most    = std::max(most, std::abs(a[k] - b[k]));
        largest = std::max(largest, std::abs(a[k]));
    }
    return most / largest;
}

std::string textOf(const std::filesystem::path& file)
{
    std::ifstream in(file);
    return {std::istreambuf_iterator<char>(in), {}};
}
}  // namespace

TEST(Checkpoint, Read_AfterWrite_GivesTheSameNumbers)
{
    const Folder folder("same");
    Checkpoint   c("kind");
    c.set("list", std::vector<double>{1.0 / 3.0, -2.5e-300, 7.0});
    c.set("empty", std::vector<double>{});
    c.set("step", 42.0);
    c.write(folder.path / "a");
    const Checkpoint back = Checkpoint::read(folder.path / "a");
    EXPECT_EQ(back.kind(), "kind");
    EXPECT_EQ(back.list("list", 3), c.list("list", 3));
    EXPECT_TRUE(back.list("empty", 0).empty());
    EXPECT_EQ(back.count("step"), 42);
    EXPECT_FALSE(back.has("other"));
    EXPECT_THROW((void)back.number("other"), std::runtime_error);
    EXPECT_THROW((void)back.list("list", 4), std::runtime_error);
    EXPECT_FALSE(std::filesystem::exists(folder.path / "a.part"));
}

TEST(Checkpoint, Read_FileCutOffAnywhere_Throws)
{
    const Folder folder("cut");
    Checkpoint   c("kind");
    c.set("list", std::vector<double>{1.0, 2.0});
    c.write(folder.path / "a");
    const auto size = std::filesystem::file_size(folder.path / "a");
    for (auto left = size; left-- > 0;)
    {
        std::filesystem::resize_file(folder.path / "a", left);
        EXPECT_THROW((void)Checkpoint::read(folder.path / "a"), std::runtime_error) << left;
    }
    EXPECT_THROW((void)Checkpoint::read(folder.path / "none"), std::runtime_error);
}

TEST(RunFiles, LastStep_StoppedAndFinishedRun_EndsAtTheLimitOrTakesAsManyAgain)
{
    EXPECT_EQ(lastStep(0, 100), 100);
    EXPECT_EQ(lastStep(40, 100), 100);
    EXPECT_EQ(lastStep(100, 100), 200);
    EXPECT_EQ(lastStep(150, 100), 250);
}

TEST(RunFiles, OpenTable_RunGoesOn_DropsTheRowsAfterItsState)
{
    const Folder                folder("table");
    const std::filesystem::path file = folder.path / "history.csv";
    std::ofstream(file) << "iter,x\n1,5\n2,6\n3,7\n4";
    openTable(file, "iter,x", 2.5) << "3,8\n";
    EXPECT_EQ(textOf(file), "iter,x\n1,5\n2,6\n3,8\n");
    (void)openTable(file, "iter,y", 2.5);  // other columns
    EXPECT_EQ(textOf(file), "iter,y\n");
}

TEST(NavierStokesSolver, Resume_StoppedRun_EndsLikeAWholeOne)
{
    const Folder folder("box");
    const auto   runs = wholeAndStopped<NavierStokesSolver>(box(), 7, 15, [](auto& s) { s.step(0.01); }, folder.path);
    EXPECT_LT(difference(runs, "velocity", 240), 1e-10);
    EXPECT_LT(difference(runs, "pressure", 120), 1e-10);
    EXPECT_NEAR(runs.first.number("residual.mass"), runs.second.number("residual.mass"), 1e-10);
}

TEST(NavierStokesSolver, Run_Resumed_FillsTheHistoryUpToTheLimit)
{
    const Folder folder("run");
    Config       c = box();
    c.set("output.dir", folder.path.string());
    NavierStokesSolver first(c);
    first.initialize();
    first.run(4);
    NavierStokesSolver second(c);
    second.initialize();
    second.resume(Checkpoint::read(folder.path / RESTART_FILE));
    second.run(9);
    EXPECT_EQ(second.steps(), 9);
    std::istringstream history(textOf(folder.path / "history.csv"));
    std::string        line;
    std::getline(history, line);
    for (int k = 1; k <= 9; ++k)
    {
        ASSERT_TRUE(std::getline(history, line)) << k;
        EXPECT_EQ(std::stoi(line), k);
    }
    EXPECT_FALSE(std::getline(history, line));
}

TEST(NavierStokesSolver, Resume_OtherMesh_Throws)
{
    Config             c = box();
    NavierStokesSolver a(c);
    a.initialize();
    c.set("mesh.Lx", std::string("2"));
    NavierStokesSolver b(c);
    b.initialize();
    EXPECT_THROW(b.resume(a.save()), std::runtime_error);
}

TEST(UnstructuredNavierStokesSolver, Resume_TurbulentRun_EndsLikeAWholeOne)
{
    const Folder folder("sst");
    Config       c = box();
    set(c, {{"solver.turbulence", "SST"}, {"solver.nu", "1e-4"}, {"bc.left.type", "INLET"},
            {"bc.left.value_x", "1"}, {"bc.right.type", "OUTLET"}, {"bc.top.value_x", "0"}});
    const auto runs =
        wholeAndStopped<UnstructuredNavierStokesSolver>(c, 20, 45, [](auto& s) { s.iterate(); }, folder.path);
    EXPECT_LT(difference(runs, "velocity", 240), 1e-9);
    EXPECT_LT(difference(runs, "pressure", 120), 1e-9);
    EXPECT_LT(difference(runs, "turbulence.0", 120), 1e-9);
}

TEST(UnstructuredNavierStokesSolver, Resume_HeatInTime_EndsLikeAWholeOne)
{
    const Folder folder("heat");
    const auto   runs = wholeAndStopped<UnstructuredNavierStokesSolver>(heatedInTime(), 3, 7,
                                                                        [](auto& s) { s.advance(); }, folder.path);
    EXPECT_LT(difference(runs, "velocity", 240), 1e-9);
    EXPECT_LT(difference(runs, "temperature", 120), 1e-9);
    EXPECT_NEAR(runs.second.number("time"), 0.14, 1e-12);
}

TEST(UnstructuredNavierStokesSolver, Resume_OtherTimeStep_GoesOnFromTheSameTime)
{
    Config                         c = heatedInTime();
    UnstructuredNavierStokesSolver a(c);
    a.initialize();
    for (int k = 0; k < 3; ++k)
        a.advance();
    c.set("solver.dt", 0.005);
    UnstructuredNavierStokesSolver b(c);
    b.initialize();
    b.resume(a.save());
    EXPECT_NEAR(b.time(), 0.06, 1e-12);
    b.advance();
    EXPECT_NEAR(b.time(), 0.065, 1e-12);
    EXPECT_EQ(b.steps(), 4);
}

TEST(UnstructuredNavierStokesSolver, Resume_SteadyFlowInTime_StartsAtZero)
{
    Config c = heatedInTime();
    c.set("solver.time_scheme", std::string("steady"));
    UnstructuredNavierStokesSolver a(c);
    a.initialize();
    for (int k = 0; k < 10; ++k)
        a.iterate();
    UnstructuredNavierStokesSolver b(heatedInTime());
    b.initialize();
    b.resume(a.save());
    EXPECT_EQ(b.steps(), 0);
    EXPECT_NEAR(b.time(), 0.0, 1e-15);
    EXPECT_GT(b.velocity().norm(), 0.01);
    b.advance();
    EXPECT_NEAR(b.time(), 0.02, 1e-12);
}

TEST(UnstructuredNavierStokesSolver, Resume_OtherMeshKindOrSpeed_ThrowsOrTakesTheNewSpeed)
{
    Config c = box();
    set(c, {{"heat.enabled", "true"}, {"bc.left.temperature", "300"}, {"bc.right.temperature", "290"},
            {"bc.left.type", "INLET"}, {"bc.left.value_x", "1"}, {"bc.right.type", "OUTLET"}});
    UnstructuredNavierStokesSolver a(c);
    a.initialize();
    a.iterate();
    const Checkpoint state = a.save();
    Config           other = c;
    other.set("mesh.Ly", 1.01);
    UnstructuredNavierStokesSolver b(other);
    b.initialize();
    EXPECT_THROW(b.resume(state), std::runtime_error);
    CompressibleSolver gas(gasInTime());
    gas.initialize();
    EXPECT_THROW(gas.resume(state), std::runtime_error);

    c.set("bc.left.value_x", 2.0);
    UnstructuredNavierStokesSolver faster(c);
    faster.initialize();
    faster.resume(state);
    EXPECT_NEAR(faster.flowOut("left"), -2.0, 1e-12);
}

TEST(UnstructuredNavierStokesSolver, Resume_MeshThatRefinesItself_SaysNo)
{
    Config c = box();
    c.set("mesh.adapt", std::string("true"));
    UnstructuredNavierStokesSolver a(c);
    a.initialize();
    EXPECT_FALSE(a.canContinue());
    EXPECT_THROW((void)a.save(), std::logic_error);
    EXPECT_THROW(a.resume(Checkpoint("flow 2D")), std::runtime_error);
}

TEST(VolumeNavierStokesSolver, Resume_StoppedRun_EndsLikeAWholeOne)
{
    const Folder folder("volume");
    Config       c = box();
    set(c, {{"mesh.dimensions", "3"}, {"mesh.Nx", "6"}, {"mesh.Ny", "6"}, {"mesh.Nz", "5"},
            {"bc.front.type", "WALL"}, {"bc.back.type", "WALL"}});
    const auto runs =
        wholeAndStopped<VolumeNavierStokesSolver>(c, 6, 14, [](auto& s) { s.iterate(); }, folder.path);
    EXPECT_LT(difference(runs, "velocity", 540), 1e-9);
    EXPECT_LT(difference(runs, "flux", runs.first.count("mesh.faces")), 1e-9);
}

TEST(CompressibleSolver, Resume_TurbulentGasInTime_EndsLikeAWholeOne)
{
    const Folder folder("gas");
    const auto   runs =
        wholeAndStopped<CompressibleSolver>(gasInTime(), 3, 7, [](auto& s) { s.advance(); }, folder.path);
    EXPECT_LT(difference(runs, "state", 512), 1e-9);
    EXPECT_LT(difference(runs, "turbulence.0", 128), 1e-9);
    EXPECT_NEAR(runs.second.number("time"), 7e-4, 1e-15);
}

TEST(CompressibleSolver, Resume_SteadyGas_EndsLikeAWholeOne)
{
    const Folder folder("steady_gas");
    Config       c = gasInTime();
    set(c, {{"solver.time_scheme", "steady"}, {"solver.turbulence", "laminar"}});
    const auto runs = wholeAndStopped<CompressibleSolver>(c, 12, 30, [](auto& s) { s.iterate(); }, folder.path);
    EXPECT_LT(difference(runs, "state", 512), 1e-9);
    EXPECT_NEAR(runs.first.number("residual"), runs.second.number("residual"), 1e-9);
}
