#include "io/CaseCatalog.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
/// Creates a fresh temp directory unique to the running test; removed on destruction.
class TempCases
{
public:
    TempCases()
    {
        const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
        m_root = fs::temp_directory_path() /
                 (std::string("lgflow_catalog_") + info->test_suite_name() + "_" + info->name());
        std::error_code ec;
        fs::remove_all(m_root, ec);
        fs::create_directories(m_root);
    }
    ~TempCases()
    {
        std::error_code ec;
        fs::remove_all(m_root, ec);
    }
    TempCases(const TempCases&)            = delete;
    TempCases& operator=(const TempCases&) = delete;

    [[nodiscard]] const fs::path& root() const { return m_root; }

    void write(const std::string& relPath, const std::string& content) const
    {
        const fs::path p = m_root / relPath;
        fs::create_directories(p.parent_path());
        std::ofstream f(p);
        f << content;
    }

private:
    fs::path m_root;
};

const std::string BASIC = "mesh.Nx = 8\nmesh.Ny = 4\n";
}  // namespace

TEST(CaseCatalog, Scan_MultipleFiles_SortedByPath)
{
    TempCases t;
    t.write("b_case/z.cfg", BASIC);
    t.write("a_case/y.cfg", BASIC);
    t.write("a_case/x.cfg", BASIC);

    const auto entries = CaseCatalog::scan(t.root());
    ASSERT_EQ(entries.size(), 3u);
    EXPECT_LT(entries[0].path, entries[1].path);
    EXPECT_LT(entries[1].path, entries[2].path);
    EXPECT_NE(entries[0].path.find("a_case/x.cfg"), std::string::npos);
    EXPECT_NE(entries[2].path.find("b_case/z.cfg"), std::string::npos);
}

TEST(CaseCatalog, Scan_TitleKeyPresent_UsesTitleWithSpaces)
{
    TempCases t;
    t.write("cav/case.cfg", BASIC + "case.title = My Fancy Cavity Re=100\n");

    const auto entries = CaseCatalog::scan(t.root());
    ASSERT_EQ(entries.size(), 1u);
    EXPECT_EQ(entries[0].title, "My Fancy Cavity Re=100");
}

TEST(CaseCatalog, Scan_TitleKeyAbsent_FallsBackToFolderAndStem)
{
    TempCases t;
    t.write("lid_driven_cavity/case_validate.cfg", BASIC);

    const auto entries = CaseCatalog::scan(t.root());
    ASSERT_EQ(entries.size(), 1u);
    EXPECT_EQ(entries[0].title, "lid_driven_cavity / case_validate");
}

TEST(CaseCatalog, Scan_MeshFileSet_Skipped)
{
    TempCases t;
    t.write("unstruct/case.cfg", BASIC + "mesh.file = something.msh\n");
    t.write("ok/case.cfg", BASIC);

    const auto entries = CaseCatalog::scan(t.root());
    ASSERT_EQ(entries.size(), 1u);
    EXPECT_NE(entries[0].path.find("ok/case.cfg"), std::string::npos);
    EXPECT_EQ(CaseCatalog::scan(t.root(), true).size(), 2u);  // the app runs them
}

TEST(CaseCatalog, Scan_MissingNx_Skipped)
{
    TempCases t;
    t.write("noNx/case.cfg", "mesh.Ny = 4\n");
    t.write("noNy/case.cfg", "mesh.Nx = 4\n");

    EXPECT_TRUE(CaseCatalog::scan(t.root()).empty());
}

TEST(CaseCatalog, Scan_ReynoldsDerivation_UsesLyOverNu)
{
    TempCases t;
    t.write("a/case.cfg", BASIC + "mesh.Ly = 2.0\nsolver.nu = 0.004\nsolver.max_iter = 777\n");
    t.write("b/case.cfg", BASIC);  // defaults: Ly = 1, nu = 0.01, max_iter = 3000

    const auto entries = CaseCatalog::scan(t.root());
    ASSERT_EQ(entries.size(), 2u);
    EXPECT_EQ(entries[0].Nx, 8);
    EXPECT_EQ(entries[0].Ny, 4);
    EXPECT_NEAR(entries[0].Re, 500.0, 1e-9);
    EXPECT_EQ(entries[0].maxIter, 777);
    EXPECT_NEAR(entries[1].Re, 100.0, 1e-9);
    EXPECT_EQ(entries[1].maxIter, 3000);
}

TEST(CaseCatalog, Scan_MalformedFile_SkippedOthersKept)
{
    TempCases t;
    t.write("bad/case.cfg", "this line has no equals sign\n");
    t.write("good/case.cfg", BASIC);

    const auto entries = CaseCatalog::scan(t.root());
    ASSERT_EQ(entries.size(), 1u);
    EXPECT_NE(entries[0].path.find("good/case.cfg"), std::string::npos);
}

TEST(CaseCatalog, Scan_EmptyOrMissingRoot_ReturnsEmpty)
{
    TempCases t;
    EXPECT_TRUE(CaseCatalog::scan(t.root()).empty());
    EXPECT_TRUE(CaseCatalog::scan(t.root() / "does_not_exist").empty());
}

TEST(CaseCatalog, IsCaseFile_Endings_BothInAnyCase)
{
    EXPECT_TRUE(CaseCatalog::isCaseFile("a/case.cfg"));
    EXPECT_TRUE(CaseCatalog::isCaseFile("wing.LGFlow"));
    EXPECT_TRUE(CaseCatalog::isCaseFile(fs::path(u8"skrzydło.lgflow")));
    EXPECT_FALSE(CaseCatalog::isCaseFile("case.cfg.bak"));
    EXPECT_FALSE(CaseCatalog::isCaseFile("lgflow"));
}

TEST(CaseCatalog, Scan_LgflowFile_IsListed)
{
    TempCases t;
    t.write("mine/wing.lgflow", BASIC);
    ASSERT_EQ(CaseCatalog::scan(t.root()).size(), 1u);
}

TEST(CaseCatalog, Scan_NonCfgFiles_Ignored)
{
    TempCases t;
    t.write("a/readme.txt", BASIC);
    t.write("a/case.cfg", BASIC);

    EXPECT_EQ(CaseCatalog::scan(t.root()).size(), 1u);
}

TEST(CaseCatalog, Scan_RealCasesDirectory_FindsRunnableCases)
{
    if (!fs::is_directory("cases"))
        GTEST_SKIP() << "cases/ not found relative to the working directory";

    const auto entries = CaseCatalog::scan("cases");
    ASSERT_EQ(entries.size(), 5u);
    EXPECT_EQ(CaseCatalog::scan("cases", true).size(), entries.size() + 20);  // two cylinders, a step, a fan, two with heat, two turbulent, seven 3D

    std::vector<std::string> titles;
    for (const auto& e : entries)
    {
        titles.push_back(e.title);
        EXPECT_EQ(e.path.rfind("cases/", 0), 0u);
        EXPECT_TRUE(fs::exists(e.path));
    }
    const auto has = [&](const std::string& s) {
        return std::find(titles.begin(), titles.end(), s) != titles.end();
    };
    EXPECT_TRUE(has("Lid-driven cavity Re=100, 64x64"));
    EXPECT_TRUE(has("Lid-driven cavity Re=100 (Ghia check)"));
    EXPECT_TRUE(has("Lid-driven cavity Re=1000 (Ghia check)"));
    EXPECT_TRUE(has("Lid-driven cavity Re=1000, van Leer (Ghia check)"));
    EXPECT_TRUE(has("Channel flow Re=100"));
}
