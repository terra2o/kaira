// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "propertydescriptor.h"

#include <kaira/shared/components.hpp>

#include <KLocalizedString>

#include <vector>

namespace ComponentDescriptors
{

inline std::vector<PropertyDescriptor<kaira::shared::Area2DComponent>> area2D()
{
    using C = kaira::shared::Area2DComponent;
    return {
        boolField(i18n("Monitoring"), &C::monitoring),
        boolField(i18n("Monitorable"), &C::monitorable),
    };
}

inline std::vector<PropertyDescriptor<kaira::shared::CharacterBody2DComponent>> characterBody2D()
{
    using C = kaira::shared::CharacterBody2DComponent;
    return {
        enumField(i18n("Motion Mode"),
                  &C::motionMode,
                  {
                      {i18n("Grounded"), static_cast<int>(kaira::shared::CharacterBody2DMotionMode::Grounded)},
                      {i18n("Floating"), static_cast<int>(kaira::shared::CharacterBody2DMotionMode::Floating)},
                  }),
        vec2Field(i18n("Up Direction"), &C::upDirection, 0.0, 1.0, 0.1),
        floatField(i18n("Floor Max Angle"), &C::floorMaxAngle, 45.0, 1.0, 0.0, 90.0),
        floatField(i18n("Floor Snap Length"), &C::floorSnapLength, 0.1, 0.05, 0.0, 10.0),
        floatField(i18n("Wall Angle"), &C::wallMinSlideAngle, 15.0, 1.0, 0.0, 90.0),
        floatField(i18n("Safe Margin"), &C::safeMargin, 0.005, 0.001, 0.0, 1.0),
        boolField(i18n("Floor Stop On Slope"), &C::floorStopOnSlope),
        boolField(i18n("Slide On Ceiling"), &C::slideOnCeiling),
    };
}

inline std::vector<PropertyDescriptor<kaira::shared::StaticBody2DComponent>> staticBody2D()
{
    using C = kaira::shared::StaticBody2DComponent;
    return {
        floatField(i18n("Friction"), &C::friction, 0.6, 0.05, 0.0, 10.0),
        floatField(i18n("Restitution"), &C::restitution, 0.0, 0.05, 0.0, 1.0),
        vec2Field(i18n("Linear Vel"), &C::constantLinearVelocity, 0.0, 0.0, 0.1),
        floatField(i18n("Angular Vel"), &C::constantAngularVelocity, 0.0, 0.1),
    };
}

inline std::vector<PropertyDescriptor<kaira::shared::AnimatableBody2DComponent>> animatableBody2D()
{
    using C = kaira::shared::AnimatableBody2DComponent;
    return {
        floatField(i18n("Friction"), &C::friction, 0.6, 0.05, 0.0, 10.0),
        floatField(i18n("Restitution"), &C::restitution, 0.0, 0.05, 0.0, 1.0),
        boolField(i18n("Sync To Physics"), &C::syncToPhysics),
    };
}

inline std::vector<PropertyDescriptor<kaira::shared::RigidBody2DComponent>> rigidBody2D()
{
    using C = kaira::shared::RigidBody2DComponent;
    return {
        floatField(i18n("Gravity Scale"), &C::gravityScale, 1.0, 0.1),
        floatField(i18n("Mass"), &C::mass, 1.0, 0.1, 0.001, 100000.0),
        floatField(i18n("Linear Damping"), &C::linearDamping, 0.0, 0.05, 0.0, 100.0),
        floatField(i18n("Angular Damping"), &C::angularDamping, 0.0, 0.05, 0.0, 100.0),
        floatField(i18n("Friction"), &C::friction, 0.3, 0.05, 0.0, 10.0),
        floatField(i18n("Restitution"), &C::restitution, 0.0, 0.05, 0.0, 1.0),
        floatField(i18n("Inertia"), &C::inertia, 0.0, 0.1, 0.0, 100000.0),
        boolField(i18n("Fixed Rotation"), &C::fixedRotation),
        boolField(i18n("Can Sleep"), &C::canSleep),
        boolField(i18n("Continuous Collision"), &C::continuousCollision),
    };
}

inline std::vector<PropertyDescriptor<kaira::shared::AudioSourceComponent>> audioSource()
{
    using C = kaira::shared::AudioSourceComponent;
    return {
        assetPathField(i18n("Audio Path"),
                       &C::audioPath,
                       i18n("audio/sound.wav"),
                       i18n("Select Audio File"),
                       i18n("Browse audio file"),
                       i18n("Audio Files (*.wav *.ogg *.mp3 *.flac)"),
                       i18n("Audio files must be located inside the current project folder.")),
        floatField(i18n("Volume"), &C::volume, 1.0, 0.05, 0.0, 1.0),
        floatField(i18n("Pitch"), &C::pitch, 1.0, 0.05, 0.1, 4.0),
        boolField(i18n("Loop"), &C::loop),
        boolField(i18n("Play on Start"), &C::playOnStart),
    };
}

inline std::vector<PropertyDescriptor<kaira::shared::PointLight2DComponent>> pointLight2D()
{
    using C = kaira::shared::PointLight2DComponent;
    return {
        boolField(i18n("Enabled"), &C::enabled),
        boolField(i18n("Cast Shadows"), &C::castShadows),
        colorRgbField(i18n("Color"), &C::color),
        floatField(i18n("Intensity"), &C::intensity, 1.0, 0.1, 0.0, 20.0),
        floatField(i18n("Radius"), &C::radius, 5.0, 0.25, 0.01, 1000.0),
        floatField(i18n("Falloff"), &C::falloff, 1.0, 0.1, 0.05, 10.0),
    };
}

inline std::vector<PropertyDescriptor<kaira::shared::DirectionalLight2DComponent>> directionalLight2D()
{
    using C = kaira::shared::DirectionalLight2DComponent;
    return {
        boolField(i18n("Enabled"), &C::enabled),
        colorRgbField(i18n("Color"), &C::color),
        floatField(i18n("Intensity"), &C::intensity, 1.0, 0.1, 0.0, 20.0),
    };
}

} // namespace ComponentDescriptors
