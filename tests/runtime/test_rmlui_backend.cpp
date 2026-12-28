// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/runtime/script_engine.hpp"
#include "kaira/runtime/signal_dispatcher.hpp"
#include "kaira/runtime/ui_context.hpp"
#include "rmlui_input.hpp"
#include "rmlui_system_interface.hpp"
#include "ui_context_internal.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>

#include <cassert>
#include <chrono>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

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
    assert(!ui.createDataModel("hud"));
    assert(!ui.hasDataModel("hud"));
    assert(!ui.setDataModelValue("hud", "score", std::int64_t{10}));
    assert(!ui.getDataModelValue("hud", "score").has_value());
    assert(!ui.bindDataModelEvent("hud", "start_game"));
    assert(!ui.removeDataModel("hud"));
    ui.clearDataModels();
    ui.clearDocuments();
}

void testEventDispatchAndSignals()
{
    UiContext ui;
    SignalDispatcher signals;
    ui.setSignalDispatcher(&signals);

    std::vector<std::string> seen;
    uint64_t selfUnsubId = kInvalidUiEventSubscriptionId;
    selfUnsubId = ui.subscribeEvent("ping", [&](std::string_view name, std::span<const UiValue> args) {
        assert(name == "ping");
        assert(args.size() == 2);
        assert(std::get<std::int64_t>(args[0]) == 7);
        assert(std::get<std::string>(args[1]) == "ok");
        seen.emplace_back("ui_listener");
        assert(ui.unsubscribeEvent(selfUnsubId));
    });
    assert(selfUnsubId != kInvalidUiEventSubscriptionId);

    const SignalConnectionId sigId = signals.connect(kUiSignalEmitterId, "ping", [&](std::span<const SignalArg> args) {
        assert(args.size() == 2);
        assert(std::get<std::int64_t>(args[0]) == 7);
        assert(std::get<std::string>(args[1]) == "ok");
        seen.emplace_back("signal");
    });
    assert(sigId != kInvalidSignalConnectionId);

    const UiValue payload[] = {std::int64_t{7}, std::string("ok")};
    ui.emitEvent("ping", payload);
    assert(seen.size() == 2);
    assert(seen[0] == "ui_listener");
    assert(seen[1] == "signal");

    seen.clear();
    ui.emitEvent("ping", payload);
    assert(seen.size() == 1);
    assert(seen[0] == "signal");

    ui.setSignalDispatcher(nullptr);
    signals.clear();
}

void testHeadlessDataModelAndLuaBridge()
{
    UiContext ui;
    assert(UiContextInternal::initHeadless(ui, 800, 600));
    assert(ui.isInitialized());

    SignalDispatcher signals;
    ui.setSignalDispatcher(&signals);

    assert(ui.createDataModel("hud"));
    assert(ui.hasDataModel("hud"));
    assert(!ui.createDataModel("hud"));
    assert(ui.setDataModelValue("hud", "score", std::int64_t{42}));
    assert(ui.setDataModelValue("hud", "label", std::string("Ready")));

    std::int64_t signalScore = -1;
    std::string signalTag;
    const SignalConnectionId sigId = signals.connect(kUiSignalEmitterId, "start_game", [&](std::span<const SignalArg> args) {
        assert(args.size() == 2);
        signalScore = std::get<std::int64_t>(args[0]);
        signalTag = std::get<std::string>(args[1]);
    });
    assert(sigId != kInvalidSignalConnectionId);

    int localCallbackCalls = 0;
    assert(ui.bindDataModelEvent("hud", "start_game", [&](std::string_view name, std::span<const UiValue> args) {
        assert(name == "start_game");
        assert(args.size() == 2);
        ++localCallbackCalls;
    }));
    // re-binding should be idempotent and replace the optional local callback
    assert(ui.bindDataModelEvent("hud", "start_game", [&](std::string_view /*name*/, std::span<const UiValue> /*args*/) {
        localCallbackCalls += 10;
    }));

    ScriptEngine scripts;
    assert(scripts.init());
    scripts.setUiContext(&ui);
    std::vector<std::string> logs;
    scripts.setLogCallback([&](ScriptLogLevel /*level*/, const std::string &msg) {
        logs.push_back(msg);
    });

    kaira::shared::Scene sharedScene;
    auto &actor = sharedScene.createEntity("HudController");
    kaira::runtime::RuntimeScene runtimeScene;
    assert(runtimeScene.instantiate(sharedScene));

    const bool loaded = scripts.loadScriptString(runtimeScene,
                                                 runtimeScene.findEntity(actor.id),
                                                 R"lua(
local subId = 0
function onReady()
    ui.set("hud", "score", 99)
    local cur = ui.get("hud", "score")
    log("initial:" .. tostring(cur))
    subId = ui.on("start_game", function(points, tag)
        log("lua_event:" .. tostring(points) .. ":" .. tostring(tag))
        ui.set("hud", "score", points + 1)
    end)
    ui.emit("manual_ping", "hi", true)
end
)lua",
                                                 "hud.lua");
    assert(loaded);

    const std::string rml = R"rml(
<rml>
<body>
    <div data-model="hud">
        <span id="score">{{score}}</span>
        <button id="play" data-event-click="start_game(score, 'go')">Play</button>
    </div>
</body>
</rml>
)rml";
    const UiDocumentHandle docHandle = ui.loadDocumentFromMemory(rml, "hud.rml");
    assert(docHandle.isValid());
    UiContextInternal::update(ui);

    Rml::Context *ctx = UiContextInternal::rawContext(ui);
    assert(ctx != nullptr);
    assert(ctx->GetNumDocuments() == 1);
    Rml::ElementDocument *doc = ctx->GetDocument(0);
    assert(doc != nullptr);

    Rml::Element *scoreEl = doc->GetElementById("score");
    assert(scoreEl != nullptr);
    assert(scoreEl->GetInnerRML() == "99");

    Rml::Element *playBtn = doc->GetElementById("play");
    assert(playBtn != nullptr);
    playBtn->Click();
    UiContextInternal::update(ui);

    assert(localCallbackCalls == 10);
    assert(signalScore == 99);
    assert(signalTag == "go");
    assert(std::get<std::int64_t>(*ui.getDataModelValue("hud", "score")) == 100);
    assert(scoreEl->GetInnerRML() == "100");

    bool sawInitial = false;
    bool sawEvent = false;
    for (const auto &entry : logs) {
        if (entry == "initial:99") {
            sawInitial = true;
        }
        if (entry == "lua_event:99:go") {
            sawEvent = true;
        }
    }
    assert(sawInitial);
    assert(sawEvent);

    // clearScene must drop Lua ui.on subscriptions without tearing down C++-owned models/documents
    scripts.clearScene();
    logs.clear();
    playBtn->Click();
    assert(logs.empty());
    assert(ui.hasDataModel("hud"));

    scripts.shutdown();
    assert(ui.unloadDocument(docHandle));
    assert(ui.removeDataModel("hud"));
    assert(!ui.hasDataModel("hud"));
    ui.setSignalDispatcher(nullptr);
    signals.clear();
    UiContextInternal::shutdown(ui);
    assert(!ui.isInitialized());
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
    testEventDispatchAndSignals();
    testHeadlessDataModelAndLuaBridge();
    testKeyAndMouseMapping();
    testScissorClamping();
    testSystemInterface();
    return 0;
}
