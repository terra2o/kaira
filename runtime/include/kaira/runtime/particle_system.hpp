// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <entt.hpp>

namespace kaira::runtime
{

class RuntimeScene;
class SignalDispatcher;

/// initializes all `ParticleEmitter2DComponent` instances in `scene`, seeding PRNGs and spawning initial one-shot bursts
void initializeParticleEmitters(RuntimeScene &scene);

/// advances all `ParticleEmitter2DComponent` instances by `deltaTime` seconds and emits `"particles_finished"` when one-shot emitters finish
void updateParticleEmitters(RuntimeScene &scene, double deltaTime, SignalDispatcher *dispatcher = nullptr);

/// enables emission on `entity` (and fires its `burstCount` when `oneShot` is true)
bool startParticleEmitter(RuntimeScene &scene, entt::entity entity);

/// stops spawning new particles on `entity` while allowing existing particles to expire naturally
bool stopParticleEmitter(RuntimeScene &scene, entt::entity entity);

/// clears live particles on `entity`, resets accumulators, enables emission, and fires `burstCount` if > 0
bool restartParticleEmitter(RuntimeScene &scene, entt::entity entity);

/// spawns `count` particles immediately (or `burstCount` when `count < 0`), clamped to `maxParticles`; returns count spawned
int emitParticleBurst(RuntimeScene &scene, entt::entity entity, int count = -1);

/// removes all currently live particles from `entity`
bool clearParticleEmitter(RuntimeScene &scene, entt::entity entity);

} // namespace kaira::runtime
