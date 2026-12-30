// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/particle_system.hpp"
#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/runtime/signal_dispatcher.hpp"

#include <cmath>
#include <iostream>

namespace
{

int g_failures = 0;

void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++g_failures;
    }
}

bool approxEqual(float a, float b, float eps = 1e-4f)
{
    return std::fabs(a - b) <= eps;
}

kaira::runtime::RuntimeScene makeEmitterScene(const kaira::shared::ParticleEmitter2DComponent &emitter, entt::entity &outEntity, kaira::shared::EntityId &outId)
{
    kaira::shared::Scene authored;
    authored.name = "ParticleTest";
    auto &entity = authored.createEntity("Emitter");
    entity.setComponent(emitter);
    outId = entity.id;

    kaira::runtime::RuntimeScene scene;
    scene.instantiate(authored);
    outEntity = scene.findEntity(outId);
    return scene;
}

void testContinuousEmissionAndCap()
{
    kaira::shared::ParticleEmitter2DComponent authored;
    authored.emitting = true;
    authored.oneShot = false;
    authored.maxParticles = 5;
    authored.emissionRate = 10.0f;
    authored.lifetimeMin = 2.0f;
    authored.lifetimeMax = 2.0f;

    entt::entity entity = entt::null;
    kaira::shared::EntityId id = 0;
    auto scene = makeEmitterScene(authored, entity, id);
    kaira::runtime::initializeParticleEmitters(scene);

    kaira::runtime::updateParticleEmitters(scene, 0.25);
    const auto &em = scene.registry().get<kaira::runtime::ParticleEmitter2DComponent>(entity);
    check(em.particles.size() == 2, "0.25s at 10/s spawns 2 particles");

    kaira::runtime::updateParticleEmitters(scene, 0.5);
    check(em.particles.size() == 5, "emission stops at maxParticles cap");
}

void testLifetimeAndKinematics()
{
    kaira::shared::ParticleEmitter2DComponent authored;
    authored.emitting = true;
    authored.oneShot = true;
    authored.burstCount = 1;
    authored.maxParticles = 10;
    authored.lifetimeMin = 1.0f;
    authored.lifetimeMax = 1.0f;
    authored.directionAngle = 0.0f;
    authored.spreadAngle = 0.0f;
    authored.speedMin = 2.0f;
    authored.speedMax = 2.0f;
    authored.gravity = {0.0f, -10.0f};
    authored.damping = 0.0f;
    authored.rotationMin = 0.0f;
    authored.rotationMax = 0.0f;
    authored.angularVelocityMin = 90.0f;
    authored.angularVelocityMax = 90.0f;

    entt::entity entity = entt::null;
    kaira::shared::EntityId id = 0;
    auto scene = makeEmitterScene(authored, entity, id);
    kaira::runtime::initializeParticleEmitters(scene);

    const auto &em = scene.registry().get<kaira::runtime::ParticleEmitter2DComponent>(entity);
    check(em.particles.size() == 1, "one-shot burst spawns immediately on init");
    check(!em.emitting, "one-shot stops emitting after initial burst");

    kaira::runtime::updateParticleEmitters(scene, 0.5);
    check(em.particles.size() == 1, "particle still alive at half lifetime");
    const auto &p = em.particles[0];
    check(approxEqual(p.velocity.x, 2.0f), "x velocity unchanged without damping");
    check(approxEqual(p.velocity.y, -5.0f), "gravity integrated into y velocity");
    check(approxEqual(p.position.x, 1.0f), "position.x integrated");
    check(approxEqual(p.position.y, -2.5f), "position.y integrated");
    check(approxEqual(p.rotation, 45.0f * (3.14159265358979323846f / 180.0f), 1e-3f), "angular velocity integrated");

    kaira::runtime::updateParticleEmitters(scene, 0.6);
    check(em.particles.empty(), "particle removed once age >= lifetime");
}

void testOneShotFinishedSignal()
{
    kaira::shared::ParticleEmitter2DComponent authored;
    authored.emitting = true;
    authored.oneShot = true;
    authored.burstCount = 3;
    authored.lifetimeMin = 0.2f;
    authored.lifetimeMax = 0.2f;

    entt::entity entity = entt::null;
    kaira::shared::EntityId id = 0;
    auto scene = makeEmitterScene(authored, entity, id);

    kaira::runtime::SignalDispatcher signals;
    int finishedCount = 0;
    signals.connect(id, "particles_finished", [&finishedCount](std::span<const kaira::runtime::SignalArg>) {
        ++finishedCount;
    });

    kaira::runtime::initializeParticleEmitters(scene);
    kaira::runtime::updateParticleEmitters(scene, 0.1, &signals);
    check(finishedCount == 0, "particles_finished not emitted while particles remain");

    kaira::runtime::updateParticleEmitters(scene, 0.2, &signals);
    check(finishedCount == 1, "particles_finished emitted once when last particle expires");

    kaira::runtime::updateParticleEmitters(scene, 0.5, &signals);
    check(finishedCount == 1, "particles_finished does not repeat");
}

void testControlsAndDeterminism()
{
    kaira::shared::ParticleEmitter2DComponent authored;
    authored.emitting = false;
    authored.oneShot = false;
    authored.maxParticles = 16;
    authored.burstCount = 4;
    authored.spreadAngle = 120.0f;
    authored.speedMin = 1.0f;
    authored.speedMax = 4.0f;
    authored.lifetimeMin = 0.5f;
    authored.lifetimeMax = 1.5f;

    entt::entity e1 = entt::null;
    entt::entity e2 = entt::null;
    kaira::shared::EntityId id1 = 0;
    kaira::shared::EntityId id2 = 0;
    auto s1 = makeEmitterScene(authored, e1, id1);
    auto s2 = makeEmitterScene(authored, e2, id2);

    kaira::runtime::initializeParticleEmitters(s1);
    kaira::runtime::initializeParticleEmitters(s2);

    check(kaira::runtime::emitParticleBurst(s1, e1) == 4, "emitBurst defaults to burstCount");
    check(kaira::runtime::emitParticleBurst(s2, e2) == 4, "second scene emitBurst spawns same count");

    const auto &em1 = s1.registry().get<kaira::runtime::ParticleEmitter2DComponent>(e1);
    const auto &em2 = s2.registry().get<kaira::runtime::ParticleEmitter2DComponent>(e2);
    for (std::size_t i = 0; i < em1.particles.size(); ++i) {
        check(approxEqual(em1.particles[i].velocity.x, em2.particles[i].velocity.x), "deterministic velocity.x");
        check(approxEqual(em1.particles[i].velocity.y, em2.particles[i].velocity.y), "deterministic velocity.y");
        check(approxEqual(em1.particles[i].lifetime, em2.particles[i].lifetime), "deterministic lifetime");
    }

    check(kaira::runtime::startParticleEmitter(s1, e1), "startParticleEmitter succeeds");
    check(em1.emitting, "emitter marked emitting after start");
    check(kaira::runtime::stopParticleEmitter(s1, e1), "stopParticleEmitter succeeds");
    check(!em1.emitting, "emitter stopped after stop");
    check(kaira::runtime::clearParticleEmitter(s1, e1), "clearParticleEmitter succeeds");
    check(em1.particles.empty(), "clear removes all particles");
    check(kaira::runtime::restartParticleEmitter(s1, e1), "restartParticleEmitter succeeds");
    check(em1.particles.size() == 4, "restart fires burstCount particles");
}

void testLocalSpaceVsWorldSpace()
{
    kaira::shared::Scene authored;
    auto &entity = authored.createEntity("MovedEmitter");
    entity.transform.position = {10.0f, 5.0f};
    entity.transform.rotation = 0.0f;

    kaira::shared::ParticleEmitter2DComponent worldEmitter;
    worldEmitter.emitting = true;
    worldEmitter.oneShot = true;
    worldEmitter.localSpace = false;
    worldEmitter.burstCount = 1;
    worldEmitter.spawnOffset = {1.0f, 2.0f};
    worldEmitter.speedMin = 0.0f;
    worldEmitter.speedMax = 0.0f;
    entity.setComponent(worldEmitter);

    kaira::runtime::RuntimeScene worldScene;
    worldScene.instantiate(authored);
    const entt::entity worldHandle = worldScene.findEntity(entity.id);
    kaira::runtime::initializeParticleEmitters(worldScene);
    const auto &wp = worldScene.registry().get<kaira::runtime::ParticleEmitter2DComponent>(worldHandle).particles[0];
    check(approxEqual(wp.position.x, 11.0f) && approxEqual(wp.position.y, 7.0f), "world-space spawn includes entity transform");

    kaira::shared::ParticleEmitter2DComponent localEmitter = worldEmitter;
    localEmitter.localSpace = true;
    entity.setComponent(localEmitter);

    kaira::runtime::RuntimeScene localScene;
    localScene.instantiate(authored);
    const entt::entity localHandle = localScene.findEntity(entity.id);
    kaira::runtime::initializeParticleEmitters(localScene);
    const auto &lp = localScene.registry().get<kaira::runtime::ParticleEmitter2DComponent>(localHandle).particles[0];
    check(approxEqual(lp.position.x, 1.0f) && approxEqual(lp.position.y, 2.0f), "local-space spawn stays in emitter local coords");
}

} // namespace

int main()
{
    testContinuousEmissionAndCap();
    testLifetimeAndKinematics();
    testOneShotFinishedSignal();
    testControlsAndDeterminism();
    testLocalSpaceVsWorldSpace();
    return g_failures == 0 ? 0 : 1;
}
