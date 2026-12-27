// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include <kaira/shared/scene_resolver.hpp>

#include <cmath>
#include <iostream>
#include <string>
#include <unordered_map>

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

bool approxEqual(float a, float b, float eps = 1e-4f)
{
    return std::fabs(a - b) <= eps;
}

#define CHECK(expr) check((expr), #expr, __LINE__)

kaira::shared::SceneLoadCallback makeMapLoader(const std::unordered_map<std::string, kaira::shared::Scene> &scenes)
{
    return [&scenes](const std::string &path, kaira::shared::Scene &outScene) -> kaira::shared::SceneIoResult {
        const auto it = scenes.find(path);
        if (it == scenes.end()) {
            return {false, "scene not found: " + path};
        }
        outScene = it->second;
        return {true, {}};
    };
}

void testNestedResolutionAndOverrideLayering()
{
    kaira::shared::Scene leaf;
    leaf.name = "Leaf";
    auto &leafSpriteEntity = leaf.createEntity("LeafSprite");
    kaira::shared::SpriteComponent leafSprite;
    leafSprite.color = {0.1f, 0.2f, 0.3f, 1.0f};
    leafSprite.layer = 1;
    leafSpriteEntity.setComponent(leafSprite);
    kaira::shared::ScriptComponent leafScript;
    leafScript.scriptPath = "scripts/leaf.lua";
    leafScript.properties.push_back({"moveSpeed", 100.0f});
    leafScript.properties.push_back({"label", std::string{"LeafLabel"}});
    leafSpriteEntity.setComponent(leafScript);
    const auto leafId = leafSpriteEntity.id;

    kaira::shared::Scene mid;
    mid.name = "Mid";
    auto &midInst = mid.createEntity("LeafInstance");
    kaira::shared::SceneInstanceComponent midRef;
    midRef.scenePath = "leaf.kscene";
    kaira::shared::EntityOverride midOv;
    midOv.targetPath = {leafId};
    midOv.properties.push_back({"sprite.layer", 5});
    midOv.properties.push_back({"name", std::string{"MidName"}});
    midOv.properties.push_back({"script.moveSpeed", 200.0f});
    midRef.overrides.push_back(midOv);
    midInst.setComponent(midRef);
    const auto midInstId = midInst.id;

    kaira::shared::Scene root;
    root.name = "Root";
    auto &rootInst = root.createEntity("MidInstance");
    kaira::shared::SceneInstanceComponent rootRef;
    rootRef.scenePath = "mid.kscene";
    kaira::shared::EntityOverride rootOv;
    rootOv.targetPath = {midInstId, leafId};
    rootOv.properties.push_back({"sprite.layer", 9});
    rootOv.properties.push_back({"script.moveSpeed", 350.0f});
    rootRef.overrides.push_back(rootOv);
    rootInst.setComponent(rootRef);

    const std::unordered_map<std::string, kaira::shared::Scene> scenes{
        {"leaf.kscene", leaf},
        {"mid.kscene", mid},
    };

    const auto res = kaira::shared::resolveScene(root, makeMapLoader(scenes), "root.kscene");
    CHECK(res.ok);
    CHECK(res.resolved.scene.entities.size() == 3);

    bool foundLeaf = false;
    for (const auto &entity : res.resolved.scene.entities) {
        const auto *sprite = entity.getComponent<kaira::shared::SpriteComponent>();
        if (sprite != nullptr) {
            foundLeaf = true;
            // outer override wins on layer, inner override preserved on name
            CHECK(sprite->layer == 9);
            CHECK(entity.name == "MidName");
            CHECK(approxEqual(sprite->color.x, 0.1f));

            const auto *script = entity.getComponent<kaira::shared::ScriptComponent>();
            CHECK(script != nullptr);
            if (script != nullptr) {
                CHECK(script->properties.size() == 2);
                float resolvedSpeed = 0.0f;
                std::string resolvedLabel;
                for (const auto &prop : script->properties) {
                    if (prop.name == "moveSpeed") {
                        resolvedSpeed = std::get<float>(prop.value);
                    } else if (prop.name == "label") {
                        resolvedLabel = std::get<std::string>(prop.value);
                    }
                }
                CHECK(approxEqual(resolvedSpeed, 350.0f));
                CHECK(resolvedLabel == "LeafLabel");
            }
        }
    }
    CHECK(foundLeaf);
}

void testCycleDetection()
{
    kaira::shared::Scene sceneA;
    auto &aInst = sceneA.createEntity("ToB");
    kaira::shared::SceneInstanceComponent toB;
    toB.scenePath = "b.kscene";
    aInst.setComponent(toB);

    kaira::shared::Scene sceneB;
    auto &bInst = sceneB.createEntity("ToA");
    kaira::shared::SceneInstanceComponent toA;
    toA.scenePath = "a.kscene";
    bInst.setComponent(toA);

    const std::unordered_map<std::string, kaira::shared::Scene> scenes{
        {"a.kscene", sceneA},
        {"b.kscene", sceneB},
    };

    const auto res = kaira::shared::resolveScene(sceneA, makeMapLoader(scenes), "a.kscene");
    CHECK(!res.ok);
}

} // namespace

int main()
{
    testNestedResolutionAndOverrideLayering();
    testCycleDetection();
    return g_failures == 0 ? 0 : 1;
}
