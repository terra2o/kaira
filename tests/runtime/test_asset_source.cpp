// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/asset_source.hpp"
#include "kaira/runtime/directory_asset_source.hpp"
#include "kaira/runtime/resource_manager.hpp"
#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/runtime/tilemap_loader.hpp"
#include "kaira/runtime/zip_asset_source.hpp"
#include "kaira/shared/project_binary_serializer.hpp"
#include "kaira/shared/project_serializer.hpp"
#include "kaira/shared/scene_binary_serializer.hpp"
#include "kaira/shared/scene_serializer.hpp"

#include <miniz.h>

#include <cassert>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace
{

struct ScopedTempDir {
    std::filesystem::path path;

    explicit ScopedTempDir(const std::string &name)
        : path(std::filesystem::temp_directory_path() / name)
    {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
        std::filesystem::create_directories(path, ec);
    }

    ~ScopedTempDir()
    {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

std::vector<uint8_t> makeMinimalSpirv()
{
    const uint32_t words[] = {
        0x07230203u, // magic
        0x00010000u, // version 1.0
        0x00000000u, // generator
        0x00000001u, // bound
        0x00000000u, // schema
    };
    const auto *begin = reinterpret_cast<const uint8_t *>(words);
    return std::vector<uint8_t>(begin, begin + sizeof(words));
}

void writeFile(const std::filesystem::path &path, const std::string &contents)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    assert(out.is_open());
    out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
}

void testNormalizeAssetPath()
{
    using kaira::runtime::normalizeAssetPath;

    assert(normalizeAssetPath("").empty());
    assert(normalizeAssetPath("/").empty());
    assert(normalizeAssetPath("./").empty());
    assert(normalizeAssetPath("assets/sprites/hero.png") == "assets/sprites/hero.png");
    assert(normalizeAssetPath("./assets\\sprites//hero.png") == "assets/sprites/hero.png");
    assert(normalizeAssetPath("/project.kaira") == "project.kaira");
    assert(normalizeAssetPath("../secret.txt").empty());
    assert(normalizeAssetPath("assets/../../secret.txt").empty());
}

void testDirectoryAssetSource()
{
    ScopedTempDir tmp("kaira_test_dir_asset_source");
    writeFile(tmp.path / "project.kaira", "[project]\nformat_version = 1\nname = \"Demo\"\n");
    writeFile(tmp.path / "scenes/main.kscene", "kaira_scene 14\n");

    kaira::runtime::DirectoryAssetSource source(tmp.path);
    assert(!source.isPacked());
    assert(source.exists("project.kaira"));
    assert(source.exists("./scenes\\main.kscene"));
    assert(!source.exists("missing.txt"));
    assert(!source.exists("../outside.txt"));

    std::string text;
    std::string error;
    assert(source.readTextFile("project.kaira", text, &error));
    assert(text.find("name = \"Demo\"") != std::string::npos);

    kaira::shared::Project project;
    const auto projResult = kaira::shared::loadProjectFromString(text, project);
    assert(projResult.ok);
    assert(project.name == "Demo");

    assert(!source.readTextFile("../outside.txt", text, &error));
    assert(!error.empty());

    const auto allFiles = source.listFiles();
    assert(allFiles.size() == 2);
    assert(allFiles[0] == "project.kaira");
    assert(allFiles[1] == "scenes/main.kscene");

    const auto sceneFiles = source.listFiles("scenes");
    assert(sceneFiles.size() == 1);
    assert(sceneFiles[0] == "scenes/main.kscene");
}

void testZipAssetSourceAndResourceManager()
{
    ScopedTempDir tmp("kaira_test_zip_asset_source");
    const std::filesystem::path zipPath = tmp.path / "game.zip";

    const std::string projectKaira =
        "[project]\n"
        "format_version = 1\n"
        "name = \"PackedDemo\"\n"
        "entry_scene = \"scenes/main.kscene\"\n";
    const std::string mainScene =
        "kaira_scene 14\n"
        "name \"Main\"\n"
        "entity 1 0 \"Root\"\n";
    const std::vector<uint8_t> spvBytes = makeMinimalSpirv();

    mz_zip_archive writer{};
    assert(mz_zip_writer_init_file(&writer, zipPath.string().c_str(), 0));
    assert(mz_zip_writer_add_mem(&writer, "project.kaira", projectKaira.data(), projectKaira.size(), MZ_BEST_SPEED));
    assert(mz_zip_writer_add_mem(&writer, "scenes/main.kscene", mainScene.data(), mainScene.size(), MZ_BEST_SPEED));
    assert(mz_zip_writer_add_mem(&writer, "shaders/test.spv", spvBytes.data(), spvBytes.size(), MZ_BEST_SPEED));
    assert(mz_zip_writer_finalize_archive(&writer));
    assert(mz_zip_writer_end(&writer));

    auto source = std::make_shared<kaira::runtime::ZipAssetSource>();
    std::string error;
    assert(source->open(zipPath, &error));
    assert(source->isOpen());
    assert(source->isPacked());
    assert(source->exists("project.kaira"));
    assert(source->exists("./scenes\\main.kscene"));
    assert(source->exists("shaders/test.spv"));
    assert(!source->exists("missing.bin"));
    assert(!source->exists("../project.kaira"));

    std::string loadedProjectText;
    assert(source->readTextFile("project.kaira", loadedProjectText, &error));
    kaira::shared::Project project;
    assert(kaira::shared::loadProjectFromString(loadedProjectText, project).ok);
    assert(project.name == "PackedDemo");
    assert(project.entryScene == "scenes/main.kscene");

    std::string loadedSceneText;
    assert(source->readTextFile("scenes/main.kscene", loadedSceneText, &error));
    kaira::shared::Scene scene;
    assert(kaira::shared::loadSceneFromString(loadedSceneText, scene).ok);
    assert(scene.entities.size() == 1);
    assert(scene.entities[0].name == "Root");

    const auto listed = source->listFiles();
    assert(listed.size() == 3);
    const auto shaderFiles = source->listFiles("shaders");
    assert(shaderFiles.size() == 1);
    assert(shaderFiles[0] == "shaders/test.spv");

    kaira::runtime::ResourceManager resources;
    resources.setAssetSource(source);
    assert(resources.isPacked());
    assert(resources.assetExists("shaders/test.spv"));

    const auto shaderHandle = resources.loadShader("shaders/test.spv", &error);
    assert(shaderHandle.isValid());
    const auto *shader = resources.getShader(shaderHandle);
    assert(shader != nullptr);
    assert(shader->spirvVersion == 0x00010000u);
    assert(shader->code.size() == 5);
}

void testCookedBinaryLoadingAndFallback()
{
    ScopedTempDir tmp("kaira_test_cooked_zip");
    const std::filesystem::path zipPath = tmp.path / "cooked.zip";

    kaira::shared::Project project;
    project.name = "CookedPackDemo";
    project.kairaVersion = "0.86.0";
    project.entryScene = "scenes/main.kscene";
    std::vector<std::uint8_t> projectBin;
    assert(kaira::shared::saveProjectBinaryToBytes(project, projectBin).ok);

    kaira::shared::Scene cookedMain;
    cookedMain.name = "CookedMain";
    auto &cookedRoot = cookedMain.createEntity("CookedRoot");
    kaira::shared::SceneInstanceComponent childInstance;
    childInstance.scenePath = "child.kscene";
    cookedRoot.setComponent(childInstance);
    std::vector<std::uint8_t> mainBin;
    assert(kaira::shared::saveSceneBinaryToBytes(cookedMain, mainBin).ok);

    const std::string textMain = "kaira_scene 14\nname \"TextMain\"\nentity 1 0 \"TextRoot\"\n  pos 0 0\n  rot 0\n  scale 1 1\n";
    const std::string textChild = "kaira_scene 14\nname \"TextChild\"\nentity 1 0 \"ChildNode\"\n  pos 5 6\n  rot 0\n  scale 1 1\n";

    kaira::shared::Scene cookedPrefab;
    cookedPrefab.name = "CookedPrefab";
    cookedPrefab.createEntity("CookedEnemy");
    std::vector<std::uint8_t> prefabBin;
    assert(kaira::shared::saveSceneBinaryToBytes(cookedPrefab, prefabBin).ok);

    const std::string corruptBytes = "BAD!";

    mz_zip_archive writer{};
    assert(mz_zip_writer_init_file(&writer, zipPath.string().c_str(), 0));
    assert(mz_zip_writer_add_mem(&writer, kaira::shared::kBinaryProjectManifestFilename, projectBin.data(), projectBin.size(), MZ_DEFAULT_COMPRESSION));
    assert(mz_zip_writer_add_mem(&writer, "scenes/main.ksceneb", mainBin.data(), mainBin.size(), MZ_DEFAULT_COMPRESSION));
    assert(mz_zip_writer_add_mem(&writer, "scenes/main.kscene", textMain.data(), textMain.size(), MZ_DEFAULT_COMPRESSION));
    assert(mz_zip_writer_add_mem(&writer, "scenes/child.kscene", textChild.data(), textChild.size(), MZ_DEFAULT_COMPRESSION));
    assert(mz_zip_writer_add_mem(&writer, "scenes/text_only.kscene", textChild.data(), textChild.size(), MZ_DEFAULT_COMPRESSION));
    assert(mz_zip_writer_add_mem(&writer, "prefabs/enemy.ksceneb", prefabBin.data(), prefabBin.size(), MZ_DEFAULT_COMPRESSION));
    assert(mz_zip_writer_add_mem(&writer, "scenes/corrupt.ksceneb", corruptBytes.data(), corruptBytes.size(), MZ_DEFAULT_COMPRESSION));
    assert(mz_zip_writer_add_mem(&writer, "scenes/corrupt.kscene", textChild.data(), textChild.size(), MZ_DEFAULT_COMPRESSION));
    assert(mz_zip_writer_finalize_archive(&writer));
    assert(mz_zip_writer_end(&writer));

    auto source = std::make_shared<kaira::runtime::ZipAssetSource>();
    std::string error;
    assert(source->open(zipPath, &error));

    std::vector<std::uint8_t> loadedProjectBin;
    assert(source->readFile(kaira::shared::kBinaryProjectManifestFilename, loadedProjectBin, &error));
    kaira::shared::Project loadedProject;
    assert(kaira::shared::loadProjectBinaryFromBytes(loadedProjectBin, loadedProject).ok);
    assert(loadedProject.name == "CookedPackDemo");

    kaira::runtime::ResourceManager resources;
    resources.setAssetSource(source);

    // cooked .ksceneb takes precedence over .kscene and resolves text child.kscene
    kaira::shared::Scene resolved;
    assert(kaira::runtime::RuntimeScene::loadResolvedFromSource("scenes/main.kscene", resources, resolved, &error));
    assert(resolved.name == "CookedMain");
    assert(resolved.entities.size() == 2);
    assert(resolved.entities[0].name == "CookedRoot");
    assert(resolved.entities[1].name == "ChildNode");

    // falls back to plain-text .kscene when no .ksceneb exists
    kaira::shared::Scene textOnly;
    assert(kaira::runtime::RuntimeScene::loadResolvedFromSource("scenes/text_only.kscene", resources, textOnly, &error));
    assert(textOnly.entities.size() == 1);
    assert(textOnly.entities[0].name == "ChildNode");

    // corrupt .ksceneb surfaces an error instead of falling back silently
    kaira::shared::Scene corruptOut;
    assert(!kaira::runtime::RuntimeScene::loadResolvedFromSource("scenes/corrupt.kscene", resources, corruptOut, &error));

    // prefab spawning from packed source loads cooked .ksceneb and text fallback
    kaira::runtime::RuntimeScene runtimeScene;
    const auto spawnedCooked = runtimeScene.instantiatePrefabFromSource("prefabs/enemy.kscene", resources, {}, false, kaira::shared::kInvalidEntityId, &error);
    assert(spawnedCooked.root != entt::null);
    const auto *cookedName = runtimeScene.getComponent<kaira::runtime::NameComponent>(spawnedCooked.root);
    assert(cookedName != nullptr && cookedName->name == "CookedEnemy");

    const auto spawnedText = runtimeScene.instantiatePrefabFromSource("scenes/text_only.kscene", resources, {}, false, kaira::shared::kInvalidEntityId, &error);
    assert(spawnedText.root != entt::null);
    const auto *textName = runtimeScene.getComponent<kaira::runtime::NameComponent>(spawnedText.root);
    assert(textName != nullptr && textName->name == "ChildNode");
}

void testExternalTsxFromZipPack()
{
    ScopedTempDir tmp("kaira_test_tsx_zip");
    const auto zipPath = tmp.path / "tilemap_pack.zip";

    const std::string tsxXml = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<tileset version="1.10" tiledversion="1.10.2" name="Terrain" tilewidth="16" tileheight="16" tilecount="4" columns="2">
 <image source="terrain.png" width="32" height="32"/>
</tileset>
)xml";

    const std::string tmxXml = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<map version="1.10" tiledversion="1.10.2" orientation="orthogonal" renderorder="right-down" width="2" height="2" tilewidth="16" tileheight="16" infinite="0">
 <tileset firstgid="1" source="../tilesets/terrain.tsx"/>
 <layer id="1" name="Ground" width="2" height="2">
  <data encoding="csv">
1,2,
3,4
</data>
 </layer>
</map>
)xml";

    const std::string missingTsxTmx = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<map version="1.10" tiledversion="1.10.2" orientation="orthogonal" renderorder="right-down" width="1" height="1" tilewidth="16" tileheight="16" infinite="0">
 <tileset firstgid="1" source="../tilesets/missing.tsx"/>
 <layer id="1" name="Ground" width="1" height="1">
  <data encoding="csv">1</data>
 </layer>
</map>
)xml";

    mz_zip_archive writer{};
    assert(mz_zip_writer_init_file(&writer, zipPath.string().c_str(), 0));
    assert(mz_zip_writer_add_mem(&writer, "tilesets/terrain.tsx", tsxXml.data(), tsxXml.size(), MZ_DEFAULT_COMPRESSION));
    assert(mz_zip_writer_add_mem(&writer, "maps/level.tmx", tmxXml.data(), tmxXml.size(), MZ_DEFAULT_COMPRESSION));
    assert(mz_zip_writer_add_mem(&writer, "maps/broken.tmx", missingTsxTmx.data(), missingTsxTmx.size(), MZ_DEFAULT_COMPRESSION));
    assert(mz_zip_writer_finalize_archive(&writer));
    assert(mz_zip_writer_end(&writer));

    auto source = std::make_shared<kaira::runtime::ZipAssetSource>();
    std::string error;
    assert(source->open(zipPath, &error));

    kaira::shared::TilemapData loaded;
    assert(kaira::runtime::loadTmxMapFromSource(*source, "maps/level.tmx", {}, loaded, &error));
    assert(loaded.width == 2 && loaded.height == 2);
    assert(loaded.tileWidth == 16 && loaded.tileHeight == 16);
    assert(loaded.tilesets.size() == 1);
    assert(loaded.tilesets[0].name == "Terrain");
    assert(loaded.tilesets[0].texturePath == "tilesets/terrain.png");
    assert(loaded.tileLayers.size() == 1);
    assert(loaded.tileLayers[0].cells.size() == 4);
    assert(loaded.tileLayers[0].cells[0].tilesetIndex == 0);
    assert(loaded.tileLayers[0].cells[3].localId == 3);

    kaira::shared::TilemapData missingOut;
    assert(!kaira::runtime::loadTmxMapFromSource(*source, "maps/broken.tmx", {}, missingOut, &error));
    assert(!error.empty());
}

} // namespace

int main()
{
    testNormalizeAssetPath();
    testDirectoryAssetSource();
    testZipAssetSourceAndResourceManager();
    testCookedBinaryLoadingAndFallback();
    testExternalTsxFromZipPack();
    std::cout << "test_asset_source passed\n";
    return 0;
}
