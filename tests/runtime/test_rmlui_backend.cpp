// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/resource_manager.hpp"
#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/runtime/script_engine.hpp"
#include "kaira/runtime/signal_dispatcher.hpp"
#include "kaira/runtime/ui_context.hpp"
#include "rmlui_input.hpp"
#include "rmlui_system_interface.hpp"
#include "rmlui_theme_icons.hpp"
#include "ui_context_internal.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Property.h>

#include <cassert>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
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

void writeTextFile(const std::filesystem::path &path, const std::string &content)
{
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    assert(out.is_open());
    out << content;
}

std::filesystem::path findSystemFont()
{
    const std::vector<std::filesystem::path> candidates = {
        "/usr/share/fonts/abattis-cantarell-fonts/Cantarell-Regular.otf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/liberation-sans-fonts/LiberationSans-Regular.ttf",
        "/usr/share/fonts/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/google-noto/NotoSans-Regular.ttf",
    };

    std::error_code ec;
    for (const auto &candidate : candidates) {
        if (std::filesystem::is_regular_file(candidate, ec) && !ec) {
            return candidate;
        }
    }
    return {};
}

void testJoinPathBehavior()
{
    ResourceManager resources;
    const std::filesystem::path fakeRoot = std::filesystem::temp_directory_path() / "kaira_join_root";
    resources.setProjectRoot(fakeRoot);

    RmlSystemInterface sys;
    sys.setResourceManager(&resources);

    Rml::String out;
    // leading '/' must stay literal instead of being stripped
    sys.JoinPath(out, "/some/doc/hud.rml", "/usr/share/fonts/test.ttf");
    assert(out == "/usr/share/fonts/test.ttf");

    sys.JoinPath(out, "ui/hud.rml", "../shared/theme.rcss");
    assert(out == (fakeRoot / "shared" / "theme.rcss").lexically_normal().generic_string());

    sys.JoinPath(out, "", "ui/menu.rml");
    assert(out == (fakeRoot / "ui" / "menu.rml").lexically_normal().generic_string());

    sys.JoinPath(out, "/abs/project/ui/hud.rml", "hud.rcss");
    assert(out == "/abs/project/ui/hud.rcss");

    sys.JoinPath(out, "/abs/project/ui/hud.rml", "");
    assert(out.empty());
}

void testProjectRelativeDocumentsFontsAndLua()
{
    ScopedTempDir temp("kaira_rmlui_project_paths_test");
    const std::filesystem::path projectA = temp.path / "project_a";
    const std::filesystem::path projectB = temp.path / "project_b";

    writeTextFile(projectA / "shared" / "theme.rcss", "#panel { width: 320px; }\n");
    writeTextFile(projectA / "ui" / "hud.rcss", "#title { height: 48px; }\n");
    writeTextFile(projectA / "ui" / "hud.rml", R"rml(
<rml>
<head>
    <link type="text/rcss" href="../shared/theme.rcss" />
    <link type="text/rcss" href="hud.rcss" />
</head>
<body>
    <div id="panel"><span id="title">Project A</span></div>
</body>
</rml>
)rml");

    writeTextFile(projectB / "ui" / "hud.rml", R"rml(
<rml>
<body>
    <div id="panel"><span id="title">Project B</span></div>
</body>
</rml>
)rml");

    ResourceManager resources;
    resources.setProjectRoot(projectA);

    UiContext ui;
    ui.setResourceManager(&resources);
    assert(UiContextInternal::initHeadless(ui, 800, 600));

    // load relative document and verify both sibling and parent-dir stylesheets applied
    const UiDocumentHandle docA = ui.loadDocumentFromFile("ui/hud.rml");
    assert(docA.isValid());
    UiContextInternal::update(ui);

    Rml::Context *ctx = UiContextInternal::rawContext(ui);
    assert(ctx != nullptr);
    Rml::ElementDocument *rawDocA = ctx->GetDocument(0);
    assert(rawDocA != nullptr);
    Rml::Element *panel = rawDocA->GetElementById("panel");
    Rml::Element *title = rawDocA->GetElementById("title");
    assert(panel != nullptr && title != nullptr);
    const Rml::Property *widthProp = panel->GetProperty("width");
    const Rml::Property *heightProp = title->GetProperty("height");
    assert(widthProp != nullptr && widthProp->ToString() == "320px");
    assert(heightProp != nullptr && heightProp->ToString() == "48px");

    // memory document with relative sourceUrl should resolve linked rcss against projectA/ui
    const std::string inlineRml = R"rml(
<rml>
<head>
    <link type="text/rcss" href="hud.rcss" />
</head>
<body>
    <span id="title">Inline</span>
</body>
</rml>
)rml";
    const UiDocumentHandle memDoc = ui.loadDocumentFromMemory(inlineRml, "ui/inline.rml");
    assert(memDoc.isValid());
    UiContextInternal::update(ui);
    Rml::ElementDocument *rawMemDoc = ctx->GetDocument(1);
    assert(rawMemDoc != nullptr);
    Rml::Element *memTitle = rawMemDoc->GetElementById("title");
    assert(memTitle != nullptr);
    const Rml::Property *memHeight = memTitle->GetProperty("height");
    assert(memHeight != nullptr && memHeight->ToString() == "48px");

    // absolute path still works even when projectRoot points elsewhere
    const std::filesystem::path absDocPath = projectB / "ui" / "hud.rml";
    const UiDocumentHandle absDoc = ui.loadDocumentFromFile(absDocPath.string());
    assert(absDoc.isValid());
    assert(ui.unloadDocument(absDoc));

    // switching projectRoot immediately affects subsequent loads without re-attaching
    resources.setProjectRoot(projectB);
    const UiDocumentHandle docB = ui.loadDocumentFromFile("ui/hud.rml");
    assert(docB.isValid());
    UiContextInternal::update(ui);
    Rml::ElementDocument *rawDocB = ctx->GetDocument(2);
    assert(rawDocB != nullptr);
    Rml::Element *titleB = rawDocB->GetElementById("title");
    assert(titleB != nullptr && titleB->GetInnerRML() == "Project B");

    // switch back to projectA and test font loading + Lua ui.load / ui.loadFont
    resources.setProjectRoot(projectA);
    const std::filesystem::path systemFont = findSystemFont();
    const bool hasSystemFont = !systemFont.empty();
    std::string relFontPath;
    if (hasSystemFont) {
        std::error_code ec;
        std::filesystem::create_directories(projectA / "fonts", ec);
        relFontPath = "fonts/test_ui" + systemFont.extension().string();
        std::filesystem::copy_file(systemFont, projectA / relFontPath, std::filesystem::copy_options::overwrite_existing, ec);
        assert(!ec);
        const bool fontOk = ui.loadFontFaceFromFile(relFontPath);
        assert(fontOk);
        const bool absFontOk = ui.loadFontFaceFromFile(systemFont.string(), true);
        assert(absFontOk);
    }

    ScriptEngine scripts;
    assert(scripts.init());
    scripts.setUiContext(&ui);
    kaira::shared::Scene sharedScene;
    auto &actor = sharedScene.createEntity("Loader");
    RuntimeScene runtimeScene;
    assert(runtimeScene.instantiate(sharedScene));

    const std::string luaSrc = "loadedHandle = 0\n"
                               "fontLoaded = false\n"
                               "function onReady()\n"
                               "    loadedHandle = ui.load('ui/hud.rml')\n"
                               "    if '" + relFontPath + "' ~= '' then\n"
                               "        fontLoaded = ui.loadFont('" + relFontPath + "', true)\n"
                               "    else\n"
                               "        fontLoaded = true\n"
                               "    end\n"
                               "    log('lua_load:' .. tostring(loadedHandle > 0) .. ':' .. tostring(fontLoaded))\n"
                               "end\n";
    std::vector<std::string> logs;
    scripts.setLogCallback([&](ScriptLogLevel /*level*/, const std::string &msg) {
        logs.push_back(msg);
    });
    const bool scriptOk = scripts.loadScriptString(runtimeScene, runtimeScene.findEntity(actor.id), luaSrc, "loader.lua");
    assert(scriptOk);
    bool sawLuaOk = false;
    for (const auto &entry : logs) {
        if (entry == "lua_load:true:true") {
            sawLuaOk = true;
        }
    }
    assert(sawLuaOk);

    scripts.shutdown();
    ui.clearDocuments();
    ui.setResourceManager(nullptr);
    assert(!ui.loadDocumentFromFile("ui/hud.rml").isValid());
    UiContextInternal::shutdown(ui);
}

void testBuiltinUiIcons()
{
    BuiltinUiIcon icon;
    assert(!generateBuiltinUiIcon("?kaira/unknown", icon));
    assert(!generateBuiltinUiIcon("icons/foo.png", icon));

    for (const char *name : {"?kaira/check", "?kaira/radio_dot", "?kaira/chevron_down"}) {
        const bool ok = generateBuiltinUiIcon(name, icon);
        assert(ok);
        assert(icon.width == 24 && icon.height == 24);
        assert(icon.rgbaPremultiplied.size() == 24u * 24u * 4u);

        // corners must stay transparent
        assert(icon.rgbaPremultiplied[3] == 0);
        // premultiplied invariant: rgb <= alpha
        bool sawOpaque = false;
        for (size_t i = 0; i < icon.rgbaPremultiplied.size(); i += 4) {
            const uint8_t r = icon.rgbaPremultiplied[i + 0];
            const uint8_t g = icon.rgbaPremultiplied[i + 1];
            const uint8_t b = icon.rgbaPremultiplied[i + 2];
            const uint8_t a = icon.rgbaPremultiplied[i + 3];
            assert(r <= a && g <= a && b <= a);
            if (a > 200) {
                sawOpaque = true;
            }
        }
        assert(sawOpaque);
    }
}

void testDefaultThemeCascadeAndToggle()
{
    UiContext ui;
    assert(ui.defaultThemeEnabled());
    assert(UiContextInternal::initHeadless(ui, 800, 600));

    // bare button gets Kaira default theme styling
    const std::string bareRml = R"rml(
<rml>
<body>
    <button id="ok">OK</button>
</body>
</rml>
)rml";
    const UiDocumentHandle bareDoc = ui.loadDocumentFromMemory(bareRml, "bare.rml");
    assert(bareDoc.isValid());
    UiContextInternal::update(ui);

    Rml::Context *ctx = UiContextInternal::rawContext(ui);
    assert(ctx != nullptr);
    Rml::Element *bareBtn = ctx->GetDocument(0)->GetElementById("ok");
    assert(bareBtn != nullptr);
    const Rml::Property *padTop = bareBtn->GetProperty("padding-top");
    assert(padTop != nullptr && padTop->ToString() == "6px");

    // author stylesheet rules override the default theme
    const std::string overrideRml = R"rml(
<rml>
<head>
    <style>
        button { padding-top: 19px; }
    </style>
</head>
<body>
    <button id="custom">Custom</button>
</body>
</rml>
)rml";
    const UiDocumentHandle overrideDoc = ui.loadDocumentFromMemory(overrideRml, "override.rml");
    assert(overrideDoc.isValid());
    UiContextInternal::update(ui);
    Rml::Element *customBtn = ctx->GetDocument(1)->GetElementById("custom");
    assert(customBtn != nullptr);
    const Rml::Property *overridePad = customBtn->GetProperty("padding-top");
    assert(overridePad != nullptr && overridePad->ToString() == "19px");

    // custom base stylesheet replaces default until cleared
    ui.setBaseStyleSheet("button { padding-top: 11px; }");
    const UiDocumentHandle customBaseDoc = ui.loadDocumentFromMemory(bareRml, "custom_base.rml");
    assert(customBaseDoc.isValid());
    UiContextInternal::update(ui);
    Rml::Element *customBaseBtn = ctx->GetDocument(2)->GetElementById("ok");
    assert(customBaseBtn != nullptr);
    const Rml::Property *basePad = customBaseBtn->GetProperty("padding-top");
    assert(basePad != nullptr && basePad->ToString() == "11px");

    ui.setBaseStyleSheet("");
    // disabling default theme via Lua ui.setDefaultTheme(false) applies to newly loaded documents
    ScriptEngine scripts;
    assert(scripts.init());
    scripts.setUiContext(&ui);
    kaira::shared::Scene sharedScene;
    auto &actor = sharedScene.createEntity("ThemeToggle");
    RuntimeScene runtimeScene;
    assert(runtimeScene.instantiate(sharedScene));
    const bool ok = scripts.loadScriptString(runtimeScene, runtimeScene.findEntity(actor.id), "function onReady() ui.setDefaultTheme(false) end", "theme.lua");
    assert(ok);
    assert(!ui.defaultThemeEnabled());

    const UiDocumentHandle unthemedDoc = ui.loadDocumentFromMemory(bareRml, "unthemed.rml");
    assert(unthemedDoc.isValid());
    UiContextInternal::update(ui);
    Rml::Element *unthemedBtn = ctx->GetDocument(3)->GetElementById("ok");
    assert(unthemedBtn != nullptr);
    const Rml::Property *unthemedPad = unthemedBtn->GetProperty("padding-top");
    assert(unthemedPad != nullptr && unthemedPad->ToString() == "0px");

    scripts.shutdown();
    ui.clearDocuments();
    UiContextInternal::shutdown(ui);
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
    testJoinPathBehavior();
    testProjectRelativeDocumentsFontsAndLua();
    testBuiltinUiIcons();
    testDefaultThemeCascadeAndToggle();
    return 0;
}
