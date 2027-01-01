// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/particle_system.hpp"

#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/runtime/signal_dispatcher.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace kaira::runtime
{

namespace
{

constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
constexpr std::uint32_t kDefaultSeedSalt = 0x9e3779b9u;

std::uint32_t seedForEntity(const entt::registry &registry, entt::entity entity)
{
    std::uint32_t seed = static_cast<std::uint32_t>(entt::to_integral(entity));
    if (const auto *idComp = registry.try_get<IdComponent>(entity)) {
        seed = static_cast<std::uint32_t>(idComp->id ^ (idComp->id >> 32));
    }
    seed ^= kDefaultSeedSalt;
    // xorshift32 never recovers from a zero state
    return seed == 0u ? 1u : seed;
}

std::uint32_t nextRandomU32(std::uint32_t &state)
{
    if (state == 0u) {
        state = 1u;
    }
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

float random01(std::uint32_t &state)
{
    // 24 bits of mantissa precision maps uniformly to [0, 1)
    return static_cast<float>(nextRandomU32(state) >> 8) * (1.0f / 16777216.0f);
}

float randomRange(std::uint32_t &state, float minVal, float maxVal)
{
    if (maxVal < minVal) {
        std::swap(minVal, maxVal);
    }
    return minVal + (maxVal - minVal) * random01(state);
}

void ensureSeeded(const entt::registry &registry, entt::entity entity, ParticleEmitter2DComponent &emitter)
{
    if (!emitter.initialized) {
        emitter.rngState = seedForEntity(registry, entity);
        emitter.initialized = true;
    }
}

void emitFinishedSignal(const entt::registry &registry, entt::entity entity, SignalDispatcher *dispatcher)
{
    if (dispatcher == nullptr) {
        return;
    }
    if (const auto *idComp = registry.try_get<IdComponent>(entity)) {
        dispatcher->emitSignal(idComp->id, "particles_finished", {});
    }
}

void spawnOneParticle(const entt::registry &registry, entt::entity entity, ParticleEmitter2DComponent &emitter)
{
    const float localX = emitter.spawnOffset.x + randomRange(emitter.rngState, -emitter.spawnArea.x * 0.5f, emitter.spawnArea.x * 0.5f);
    const float localY = emitter.spawnOffset.y + randomRange(emitter.rngState, -emitter.spawnArea.y * 0.5f, emitter.spawnArea.y * 0.5f);

    const float halfSpread = emitter.spreadAngle * 0.5f;
    const float angleDeg = emitter.directionAngle + randomRange(emitter.rngState, -halfSpread, halfSpread);
    const float angleRad = angleDeg * kDegToRad;
    const float speed = randomRange(emitter.rngState, emitter.speedMin, emitter.speedMax);
    const float vxLocal = std::cos(angleRad) * speed;
    const float vyLocal = std::sin(angleRad) * speed;

    Particle2D particle;
    particle.age = 0.0f;
    particle.lifetime = std::max(0.001f, randomRange(emitter.rngState, emitter.lifetimeMin, emitter.lifetimeMax));
    particle.rotation = randomRange(emitter.rngState, emitter.rotationMin, emitter.rotationMax) * kDegToRad;
    particle.angularVelocity = randomRange(emitter.rngState, emitter.angularVelocityMin, emitter.angularVelocityMax) * kDegToRad;
    particle.sizeStart = emitter.sizeStart;
    particle.sizeEnd = emitter.sizeEnd;
    particle.colorStart = emitter.colorStart;
    particle.colorEnd = emitter.colorEnd;

    if (emitter.localSpace) {
        particle.position = {localX, localY};
        particle.velocity = {vxLocal, vyLocal};
    } else if (const auto *world = registry.try_get<WorldTransformComponent>(entity)) {
        const shared::Mat3 &m = world->world;
        particle.position = {
            m[0][0] * localX + m[1][0] * localY + m[2][0],
            m[0][1] * localX + m[1][1] * localY + m[2][1],
        };
        const float worldRot = std::atan2(m[0][1], m[0][0]);
        const float c = std::cos(worldRot);
        const float s = std::sin(worldRot);
        particle.velocity = {
            vxLocal * c - vyLocal * s,
            vxLocal * s + vyLocal * c,
        };
    } else {
        particle.position = {localX, localY};
        particle.velocity = {vxLocal, vyLocal};
    }

    emitter.particles.push_back(particle);
}

int spawnParticles(const entt::registry &registry, entt::entity entity, ParticleEmitter2DComponent &emitter, int count)
{
    if (count <= 0 || emitter.maxParticles <= 0) {
        return 0;
    }
    ensureSeeded(registry, entity, emitter);
    const std::size_t cap = static_cast<std::size_t>(emitter.maxParticles);
    int spawned = 0;
    while (spawned < count && emitter.particles.size() < cap) {
        spawnOneParticle(registry, entity, emitter);
        ++spawned;
    }
    return spawned;
}

} // namespace

void initializeParticleEmitters(RuntimeScene &scene)
{
    auto &registry = scene.registry();
    auto view = registry.view<ParticleEmitter2DComponent>();
    for (const entt::entity entity : view) {
        if (!scene.isEntityEnabledInHierarchy(entity)) {
            continue;
        }
        auto &emitter = view.get<ParticleEmitter2DComponent>(entity);
        emitter.particles.clear();
        emitter.emitAccumulator = 0.0f;
        emitter.finishedEmitted = false;
        emitter.initialized = true;
        emitter.rngState = seedForEntity(registry, entity);
        if (emitter.maxParticles > 0) {
            emitter.particles.reserve(static_cast<std::size_t>(emitter.maxParticles));
        }
        if (emitter.emitting && emitter.burstCount > 0) {
            spawnParticles(registry, entity, emitter, emitter.burstCount);
            if (emitter.oneShot) {
                emitter.emitting = false;
            }
        }
    }
}

void updateParticleEmitters(RuntimeScene &scene, double deltaTime, SignalDispatcher *dispatcher)
{
    if (deltaTime <= 0.0) {
        return;
    }

    const float dt = static_cast<float>(deltaTime);
    auto &registry = scene.registry();
    auto view = registry.view<ParticleEmitter2DComponent>();
    // snapshot handles so signal callbacks mutating the registry cannot invalidate iteration
    std::vector<entt::entity> entities(view.begin(), view.end());

    for (const entt::entity entity : entities) {
        if (!registry.valid(entity) || !scene.isEntityEnabledInHierarchy(entity)) {
            continue;
        }
        auto *emitter = registry.try_get<ParticleEmitter2DComponent>(entity);
        if (emitter == nullptr) {
            continue;
        }

        ensureSeeded(registry, entity, *emitter);

        const float dampingFactor = std::max(0.0f, 1.0f - emitter->damping * dt);
        std::size_t i = 0;
        while (i < emitter->particles.size()) {
            Particle2D &p = emitter->particles[i];
            p.age += dt;
            if (p.age >= p.lifetime) {
                emitter->particles[i] = emitter->particles.back();
                emitter->particles.pop_back();
                continue;
            }
            p.velocity += emitter->gravity * dt;
            p.velocity *= dampingFactor;
            p.position += p.velocity * dt;
            p.rotation += p.angularVelocity * dt;
            ++i;
        }

        if (emitter->emitting && emitter->maxParticles > 0) {
            if (emitter->oneShot && emitter->burstCount > 0) {
                spawnParticles(registry, entity, *emitter, emitter->burstCount);
                emitter->emitting = false;
            } else if (emitter->emissionRate > 0.0f) {
                emitter->emitAccumulator += emitter->emissionRate * dt;
                const int toSpawn = static_cast<int>(std::floor(emitter->emitAccumulator));
                if (toSpawn > 0) {
                    emitter->emitAccumulator -= static_cast<float>(toSpawn);
                    spawnParticles(registry, entity, *emitter, toSpawn);
                }
            }
        }

        if (emitter->oneShot && !emitter->emitting && emitter->particles.empty() && !emitter->finishedEmitted) {
            emitter->finishedEmitted = true;
            emitFinishedSignal(registry, entity, dispatcher);
        }
    }
}

bool startParticleEmitter(RuntimeScene &scene, entt::entity entity)
{
    auto &registry = scene.registry();
    if (!registry.valid(entity)) {
        return false;
    }
    auto *emitter = registry.try_get<ParticleEmitter2DComponent>(entity);
    if (emitter == nullptr) {
        return false;
    }
    ensureSeeded(registry, entity, *emitter);
    emitter->emitting = true;
    emitter->finishedEmitted = false;
    if (emitter->oneShot && emitter->burstCount > 0) {
        spawnParticles(registry, entity, *emitter, emitter->burstCount);
        emitter->emitting = false;
    }
    return true;
}

bool stopParticleEmitter(RuntimeScene &scene, entt::entity entity)
{
    auto &registry = scene.registry();
    if (!registry.valid(entity)) {
        return false;
    }
    auto *emitter = registry.try_get<ParticleEmitter2DComponent>(entity);
    if (emitter == nullptr) {
        return false;
    }
    emitter->emitting = false;
    return true;
}

bool restartParticleEmitter(RuntimeScene &scene, entt::entity entity)
{
    auto &registry = scene.registry();
    if (!registry.valid(entity)) {
        return false;
    }
    auto *emitter = registry.try_get<ParticleEmitter2DComponent>(entity);
    if (emitter == nullptr) {
        return false;
    }
    ensureSeeded(registry, entity, *emitter);
    emitter->particles.clear();
    emitter->emitAccumulator = 0.0f;
    emitter->finishedEmitted = false;
    emitter->emitting = true;
    if (emitter->burstCount > 0) {
        spawnParticles(registry, entity, *emitter, emitter->burstCount);
        if (emitter->oneShot) {
            emitter->emitting = false;
        }
    }
    return true;
}

int emitParticleBurst(RuntimeScene &scene, entt::entity entity, int count)
{
    auto &registry = scene.registry();
    if (!registry.valid(entity)) {
        return 0;
    }
    auto *emitter = registry.try_get<ParticleEmitter2DComponent>(entity);
    if (emitter == nullptr) {
        return 0;
    }
    const int resolvedCount = (count < 0) ? emitter->burstCount : count;
    if (resolvedCount <= 0) {
        return 0;
    }
    emitter->finishedEmitted = false;
    return spawnParticles(registry, entity, *emitter, resolvedCount);
}

bool clearParticleEmitter(RuntimeScene &scene, entt::entity entity)
{
    auto &registry = scene.registry();
    if (!registry.valid(entity)) {
        return false;
    }
    auto *emitter = registry.try_get<ParticleEmitter2DComponent>(entity);
    if (emitter == nullptr) {
        return false;
    }
    emitter->particles.clear();
    emitter->emitAccumulator = 0.0f;
    return true;
}

} // namespace kaira::runtime
