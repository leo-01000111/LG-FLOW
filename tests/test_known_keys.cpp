#include "utils/KnownKeys.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>

namespace
{
const std::filesystem::path SOURCE = LGFLOW_SOURCE_DIR;
}

TEST(KnownKeys, UnknownKeys_Misspelt_AreNamedWithTheNearest)
{
    Config config;
    for (const char* key : {"solver.nu", "bc.top.value", "bc.top.valeu", "solver.clf", "bc.tpo.type", "mesh.region.1.cel",
                            "sheet.1.file", "bc.fin.type", "weather.today", "validation.anything"})
        config.set(key, 1);
    config.set<std::string>("sheet.1.name", "fin");
    const std::vector<UnknownKey> unknown = unknownKeys(config);
    ASSERT_EQ(unknown.size(), 5u);
    EXPECT_EQ(unknown[0].key, "bc.top.valeu");
    EXPECT_EQ(unknown[0].nearest, "bc.top.value");
    EXPECT_EQ(unknown[1].nearest, "bc.top.type");
    EXPECT_EQ(unknown[2].nearest, "mesh.region.1.cell");
    EXPECT_EQ(unknown[3].nearest, "solver.cfl");
    EXPECT_EQ(unknown[4].key, "weather.today");
    EXPECT_TRUE(unknown[4].nearest.empty());
    EXPECT_NE(describe(unknown[3]).find("solver.cfl"), std::string::npos);
}

TEST(KnownKeys, UnknownKeys_MeshFile_MayHaveAnySides)
{
    Config config;
    config.set<std::string>("mesh.file", "pipe.msh");
    config.set<std::string>("bc.tpo.type", "WALL");
    EXPECT_TRUE(unknownKeys(config).empty());
}

TEST(KnownKeys, UnknownKeys_ShippedCases_HaveNone)
{
    int cases = 0;
    for (const auto& file : std::filesystem::recursive_directory_iterator(SOURCE / "cases"))
        if (file.path().extension() == ".cfg")
        {
            Config config;
            config.load(file.path().string());
            ++cases;
            for (const UnknownKey& unknown : unknownKeys(config))
                ADD_FAILURE() << file.path() << ": " << unknown.key;
        }
    EXPECT_GT(cases, 15);
}

TEST(KnownKeys, UnknownKeys_KeysInTheSources_AreAllKnown)
{
    // get<double>("solver.nu"), has(key + ".thermal"), but not "mesh.N" + axis
    const std::regex READ("onfig\\.(?:get<[^>]*>|has)\\(\\s*(key \\+ )?\"([A-Za-z_]*\\.[A-Za-z_]+)\"\\s*[,)]");
    int              found = 0;
    for (const char* folder : {"src/solver", "src/mesh", "src/io", "src/core"})
        for (const auto& file : std::filesystem::recursive_directory_iterator(SOURCE / folder))
        {
            std::ifstream     in(file.path());
            const std::string text{std::istreambuf_iterator<char>(in), {}};
            for (auto match = std::sregex_iterator(text.begin(), text.end(), READ); match != std::sregex_iterator();
                 ++match)
            {
                Config config;
                config.set(((*match)[1].matched ? "bc.left" : "") + (*match)[2].str(), 1);
                ++found;
                for (const UnknownKey& unknown : unknownKeys(config))
                    ADD_FAILURE() << file.path() << ": " << unknown.key;
            }
        }
    EXPECT_GT(found, 60);
}
