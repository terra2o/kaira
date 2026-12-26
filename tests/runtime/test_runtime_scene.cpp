// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include <kaira/runtime/runtime_scene.hpp>

#include <cmath>
#include <iostream>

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

bool approxEqual(float a, float b, float eps = 1e-3f)
{
    return std::fabs(a - b) <= eps;
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void testInstantiateAndWorldTransforms()
{
    kaira::shared::Scene sharedScene;
    sharedScene.name = "Test Scene";

    auto &parent = sharedScene.createEntity("Parent");
    const auto parentId = parent.id;
    parent.transform.position = {10.0f, 20.0f};
    parent.transform.scale = {2.0f, 2.0f};

    auto &child = sharedScene.createEntity("Child", parentId);
    const auto childId = child.id;
    child.transform.position = {3.0f, -5.0f};

    kaira::runtime::RuntimeScene runtimeScene;
    CHECK(runtimeScene.empty());
    CHECK(runtimeScene.instantiate(sharedScene));
    CHECK(!runtimeScene.empty());
    CHECK(runtimeScene.name() == "Test Scene");

    runtimeScene.updateWorldTransforms();

    const entt::entity childHandle = runtimeScene.findEntity(childId);
    CHECK(childHandle != entt::null);
    if (childHandle != entt::null) {
        const auto &wt = runtimeScene.registry().get<kaira::runtime::WorldTransformComponent>(childHandle);
        const glm::vec3 origin = wt.world * glm::vec3(0.0f, 0.0f, 1.0f);
        CHECK(approxEqual(origin.x, 16.0f));
        CHECK(approxEqual(origin.y, 10.0f));
    }

    runtimeScene.clear();
    CHECK(runtimeScene.empty());
    CHECK(runtimeScene.findEntity(parentId) == entt::null);
}

void testPrimaryCamera()
{
    kaira::shared::Scene sharedScene;
    auto &camEntity = sharedScene.createEntity("Main Camera");
    const auto camId = camEntity.id;
    camEntity.transform.position = {4.0f, -2.0f};

    kaira::shared::Camera2DComponent camComp;
    camComp.zoom = 2.0f;
    camComp.nearPlane = -5.0f;
    camComp.farPlane = 5.0f;
    camComp.primary = true;
    camEntity.setComponent(camComp);

    kaira::runtime::RuntimeScene runtimeScene;
    CHECK(runtimeScene.instantiate(sharedScene));
    runtimeScene.updateWorldTransforms();

    CHECK(runtimeScene.findPrimaryCamera() == runtimeScene.findEntity(camId));

    const auto built = runtimeScene.buildPrimaryCamera(800.0f, 600.0f);
    CHECK(built.has_value());
    if (built.has_value()) {
        CHECK(approxEqual(built->position.x, 4.0f));
        CHECK(approxEqual(built->position.y, -2.0f));
        CHECK(approxEqual(built->zoom, 2.0f));
        CHECK(approxEqual(built->viewportWidth, 800.0f));
        CHECK(approxEqual(built->viewportHeight, 600.0f));
    }
}

void testSpriteTexturePathPreserved()
{
    kaira::shared::Scene sharedScene;
    auto &spriteEntity = sharedScene.createEntity("Sprite");
    const auto spriteId = spriteEntity.id;

    kaira::shared::SpriteComponent spriteComp;
    spriteComp.texturePath = "textures/player.png";
    spriteComp.size = {64.0f, 32.0f};
    spriteComp.layer = 3;
    spriteComp.flipX = true;
    spriteEntity.setComponent(spriteComp);

    kaira::runtime::RuntimeScene runtimeScene;
    CHECK(runtimeScene.instantiate(sharedScene));

    const auto handle = runtimeScene.findEntity(spriteId);
    CHECK(handle != entt::null);
    const auto *runtimeSprite = runtimeScene.registry().try_get<kaira::runtime::SpriteComponent>(handle);
    CHECK(runtimeSprite != nullptr);
    if (runtimeSprite != nullptr) {
        CHECK(runtimeSprite->texturePath == "textures/player.png");
        CHECK(approxEqual(runtimeSprite->size.x, 64.0f));
        CHECK(approxEqual(runtimeSprite->size.y, 32.0f));
        CHECK(runtimeSprite->layer == 3);
        CHECK(runtimeSprite->flipX);
    }
}

} // namespace

int main()
{
    testInstantiateAndWorldTransforms();
    testPrimaryCamera();
    testSpriteTexturePathPreserved();
    return g_failures == 0 ? 0 : 1;
}
