// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include <kaira/shared/project_serializer.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace
{

int g_failures = 0;

void check(bool condition, const char *message, int line)
{
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << message << '\n';
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

struct TempFile {
    std::filesystem::path path;

    explicit TempFile(const std::string &name)
        : path(std::filesystem::temp_directory_path() / name)
    {
    }

    ~TempFile()
    {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }

    [[nodiscard]] std::string string() const
    {
        return path.string();
    }
};

void writeText(const std::filesystem::path &path, const std::string &content)
{
    std::ofstream out(path, std::ios::out | std::ios::trunc);
    out << content;
}

void testRoundTrip()
{
    TempFile tmp("kaira_test_project_roundtrip.kaira");

    kaira::shared::Project saved;
    saved.name = "My \"Quoted\" Game";
    saved.kairaVersion = "0.34.0";
    saved.entryScene = "scenes/main.kscene";
    saved.textureFilter = kaira::shared::TextureFilter::Nearest;
    saved.gravity = {1.5f, -20.0f};
    saved.scriptingMode = kaira::shared::ScriptingMode::Hybrid;
    saved.cppBuildDir = "build/custom";
    saved.cppTarget = "my_game";
    saved.cppExecutable = "bin/my_game";

    const auto saveRes = kaira::shared::saveProject(saved, tmp.string());
    CHECK(saveRes.ok);

    kaira::shared::Project loaded;
    const auto loadRes = kaira::shared::loadProject(tmp.string(), loaded);
    CHECK(loadRes.ok);
    CHECK(!loadRes.migrated);
    CHECK(loadRes.loadedVersion == kaira::shared::kProjectFormatVersion);
    CHECK(loaded.formatVersion == kaira::shared::kProjectFormatVersion);
    CHECK(loaded.name == saved.name);
    CHECK(loaded.kairaVersion == saved.kairaVersion);
    CHECK(loaded.entryScene == saved.entryScene);
    CHECK(loaded.textureFilter == kaira::shared::TextureFilter::Nearest);
    CHECK(std::fabs(loaded.gravity.x - 1.5f) < 1e-5f);
    CHECK(std::fabs(loaded.gravity.y - (-20.0f)) < 1e-5f);
    CHECK(loaded.scriptingMode == kaira::shared::ScriptingMode::Hybrid);
    CHECK(loaded.cppBuildDir == "build/custom");
    CHECK(loaded.cppTarget == "my_game");
    CHECK(loaded.cppExecutable == "bin/my_game");

    saved.scriptingMode = kaira::shared::ScriptingMode::Cpp;
    CHECK(kaira::shared::saveProject(saved, tmp.string()).ok);
    kaira::shared::Project loadedCpp;
    CHECK(kaira::shared::loadProject(tmp.string(), loadedCpp).ok);
    CHECK(loadedCpp.scriptingMode == kaira::shared::ScriptingMode::Cpp);
}

void testCommentsAndUnknownSection()
{
    TempFile tmp("kaira_test_project_comments.kaira");
    writeText(tmp.path,
              "# leading comment\n"
              "; another comment\n"
              "\n"
              "[future_section]\n"
              "some_key = ignored_value\n"
              "\n"
              "[project]\n"
              "format_version = 1\n"
              "name = PlainName\n"
              "entry_scene = main.kscene\n");

    kaira::shared::Project loaded;
    const auto res = kaira::shared::loadProject(tmp.string(), loaded);
    CHECK(res.ok);
    CHECK(loaded.name == "PlainName");
    CHECK(loaded.entryScene == "main.kscene");
    CHECK(std::fabs(loaded.gravity.x - kaira::shared::kDefaultGravity.x) < 1e-5f);
    CHECK(std::fabs(loaded.gravity.y - kaira::shared::kDefaultGravity.y) < 1e-5f);
    CHECK(loaded.scriptingMode == kaira::shared::ScriptingMode::Lua);
    CHECK(loaded.cppBuildDir.empty());
    CHECK(loaded.cppTarget.empty());
    CHECK(loaded.cppExecutable.empty());
}

void testMissingFile()
{
    kaira::shared::Project loaded;
    const auto res = kaira::shared::loadProject("/nonexistent/path/project.kaira", loaded);
    CHECK(!res.ok);
}

void testMissingRequiredFields()
{
    TempFile tmpNoSection("kaira_test_project_nosection.kaira");
    writeText(tmpNoSection.path, "format_version = 1\nname = Test\n");

    kaira::shared::Project loaded;
    CHECK(!kaira::shared::loadProject(tmpNoSection.string(), loaded).ok);

    TempFile tmpNoVersion("kaira_test_project_noversion.kaira");
    writeText(tmpNoVersion.path, "[project]\nname = Test\n");
    CHECK(!kaira::shared::loadProject(tmpNoVersion.string(), loaded).ok);

    TempFile tmpNoName("kaira_test_project_noname.kaira");
    writeText(tmpNoName.path, "[project]\nformat_version = 1\n");
    CHECK(!kaira::shared::loadProject(tmpNoName.string(), loaded).ok);
}

void testUnsupportedVersionAndMalformedLines()
{
    TempFile tmpBadVersion("kaira_test_project_badver.kaira");
    writeText(tmpBadVersion.path, "[project]\nformat_version = 999\nname = Test\n");

    kaira::shared::Project loaded;
    CHECK(!kaira::shared::loadProject(tmpBadVersion.string(), loaded).ok);

    TempFile tmpBadHeader("kaira_test_project_badhdr.kaira");
    writeText(tmpBadHeader.path, "[project\nformat_version = 1\nname = Test\n");
    CHECK(!kaira::shared::loadProject(tmpBadHeader.string(), loaded).ok);

    TempFile tmpNoEquals("kaira_test_project_noeq.kaira");
    writeText(tmpNoEquals.path, "[project]\nformat_version = 1\njust_a_token\n");
    CHECK(!kaira::shared::loadProject(tmpNoEquals.string(), loaded).ok);

    TempFile tmpBadFilter("kaira_test_project_badfilter.kaira");
    writeText(tmpBadFilter.path, "[project]\nformat_version = 1\nname = Test\ntexture_filter = anisotropic\n");
    CHECK(!kaira::shared::loadProject(tmpBadFilter.string(), loaded).ok);

    TempFile tmpBadGravity("kaira_test_project_badgravity.kaira");
    writeText(tmpBadGravity.path, "[project]\nformat_version = 1\nname = Test\ngravity = 0.0\n");
    CHECK(!kaira::shared::loadProject(tmpBadGravity.string(), loaded).ok);

    TempFile tmpNonFiniteGravity("kaira_test_project_nan_gravity.kaira");
    writeText(tmpNonFiniteGravity.path, "[project]\nformat_version = 1\nname = Test\ngravity = nan -9.81\n");
    CHECK(!kaira::shared::loadProject(tmpNonFiniteGravity.string(), loaded).ok);

    TempFile tmpBadScriptingMode("kaira_test_project_bad_scripting_mode.kaira");
    writeText(tmpBadScriptingMode.path, "[project]\nformat_version = 1\nname = Test\nscripting_mode = python\n");
    CHECK(!kaira::shared::loadProject(tmpBadScriptingMode.string(), loaded).ok);
}

} // namespace

int main()
{
    testRoundTrip();
    testCommentsAndUnknownSection();
    testMissingFile();
    testMissingRequiredFields();
    testUnsupportedVersionAndMalformedLines();
    return g_failures == 0 ? 0 : 1;
}
