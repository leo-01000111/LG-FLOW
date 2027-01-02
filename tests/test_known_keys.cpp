#include "utils/KnownKeys.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace
{
const std::filesystem::path SOURCE = LGFLOW_SOURCE_DIR;

/// The keys read by get<double>("solver.nu") or has(key + ".thermal") in a source text, but not "mesh.N" + axis.
std::vector<std::string> keysReadIn(std::string_view text)
{
    constexpr std::string_view CONFIG = "onfig.", SPACE = " \t\r\n", SIDE = "key + ";
    std::vector<std::string>   keys;
    for (std::size_t at = text.find(CONFIG); at != std::string_view::npos; at = text.find(CONFIG, at + 1))
    {
        std::string_view rest = text.substr(at + CONFIG.size());
        if (!rest.starts_with("get<") && !rest.starts_with("has("))
            continue;
        const auto skip = [&rest](std::size_t count) { rest.remove_prefix(std::min(count, rest.size())); };
        skip(rest.find('('));
        skip(1);
        skip(rest.find_first_not_of(SPACE));
        const bool side = rest.starts_with(SIDE);
        skip(side ? SIDE.size() : 0);
        if (!rest.starts_with('"'))
            continue;
        skip(1);
        const std::string name(rest.substr(0, rest.find('"')));
        skip(name.size() + 1);
        skip(rest.find_first_not_of(SPACE));
        if (name.find('.') != std::string::npos && (rest.starts_with(',') || rest.starts_with(')')))
            keys.push_back((side ? "bc.left" : "") + name);
    }
    return keys;
}
}  // namespace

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
    int found = 0;
    for (const char* folder : {"src/solver", "src/mesh", "src/io", "src/core"})
        for (const auto& file : std::filesystem::recursive_directory_iterator(SOURCE / folder))
        {
            std::ifstream     in(file.path());
            const std::string text{std::istreambuf_iterator<char>(in), {}};
            for (const std::string& key : keysReadIn(text))
            {
                Config config;
                config.set(key, 1);
                ++found;
                for (const UnknownKey& unknown : unknownKeys(config))
                    ADD_FAILURE() << file.path() << ": " << unknown.key;
            }
        }
    EXPECT_GT(found, 60);
}
