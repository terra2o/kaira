// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <kaira/runtime/engine.hpp>

#include <Qt>

class QWindow;

/// extracts the platform-specific native window handle for embedding `kaira::runtime::Engine`
kaira::runtime::NativeWindowHandle nativeWindowHandleFor(const QWindow *window);

/// converts a Qt key code into a runtime `KeyCode`
kaira::runtime::KeyCode qtKeyToKeyCode(int qtKey);

/// converts a Qt mouse button into a runtime `MouseButton`
kaira::runtime::MouseButton qtButtonToMouseButton(Qt::MouseButton button);
