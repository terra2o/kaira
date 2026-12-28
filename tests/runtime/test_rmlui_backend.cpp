// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/ui_context.hpp"
#include "rmlui_input.hpp"
#include "rmlui_system_interface.hpp"

#include <cassert>
#include <chrono>
#include <thread>

using namespace kaira::runtime;

namespace
{

void testUiContextDefaults()
{
    UiContext ui;
    assert(!ui.isInitialized());
    assert(!ui.loadDocumentFromMemory("<rml><body>hi</body></rml>").isValid());
    assert(!ui.loadDocumentFromFile("missing.rml").isValid());
    assert(!ui.unloadDocument(UiDocumentHandle{}));
    assert(!ui.setDocumentVisible(UiDocumentHandle{}, true));
    assert(!ui.loadFontFaceFromFile("missing.ttf"));
    ui.clearDocuments();
}

void testKeyAndMouseMapping()
{
    assert(toRmlKeyIdentifier(KeyCode::A) == Rml::Input::KI_A);
    assert(toRmlKeyIdentifier(KeyCode::Escape) == Rml::Input::KI_ESCAPE);
    assert(toRmlKeyIdentifier(KeyCode::Enter) == Rml::Input::KI_RETURN);
    assert(toRmlKeyIdentifier(KeyCode::F12) == Rml::Input::KI_F12);
    assert(toRmlKeyIdentifier(KeyCode::Unknown) == Rml::Input::KI_UNKNOWN);

    assert(toRmlMouseButton(MouseButton::Left) == 0);
    assert(toRmlMouseButton(MouseButton::Right) == 1);
    assert(toRmlMouseButton(MouseButton::Middle) == 2);
    assert(toRmlMouseButton(MouseButton::X1) == -1);
}

void testScissorClamping()
{
    const auto inside = clampUiScissorRect(10, 20, 100, 50, 800, 600);
    assert(inside.x == 10 && inside.y == 20 && inside.width == 100 && inside.height == 50);

    const auto clipped = clampUiScissorRect(-20, -10, 120, 80, 100, 60);
    assert(clipped.x == 0 && clipped.y == 0 && clipped.width == 100 && clipped.height == 60);

    const auto outside = clampUiScissorRect(900, 700, 50, 50, 800, 600);
    assert(outside.x == 800 && outside.y == 600 && outside.width == 0 && outside.height == 0);

    const auto empty = clampUiScissorRect(10, 10, 0, 50, 800, 600);
    assert(empty.width == 0 && empty.height == 0);

    const auto zeroExtent = clampUiScissorRect(0, 0, 100, 100, 0, 0);
    assert(zeroExtent.width == 0 && zeroExtent.height == 0);
}

void testSystemInterface()
{
    RmlSystemInterface sys;
    const double t0 = sys.GetElapsedTime();
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    const double t1 = sys.GetElapsedTime();
    assert(t0 >= 0.0);
    assert(t1 >= t0);
    assert(sys.LogMessage(Rml::Log::LT_INFO, "rmlui backend test message"));
}

} // namespace

int main()
{
    testUiContextDefaults();
    testKeyAndMouseMapping();
    testScissorClamping();
    testSystemInterface();
    return 0;
}
