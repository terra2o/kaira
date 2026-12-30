// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/resource_manager.hpp"
#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/runtime/script_engine.hpp"
#include "kaira/runtime/signal_dispatcher.hpp"
#include "kaira/runtime/ui_context.hpp"
#include "rmlui_builtin_templates.hpp"
#include "rmlui_file_interface.hpp"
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
    assert(!ui.loadSystemFallbackFont());
    assert(!ui.hasFallbackFont());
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
    log("has_model:" .. tostring(ui.hasModel("hud")) .. ":" .. tostring(ui.hasModel("missing")))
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

    bool sawHasModel = false;
    bool sawInitial = false;
    bool sawEvent = false;
    for (const auto &entry : logs) {
        if (entry == "has_model:true:false") {
            sawHasModel = true;
        }
        if (entry == "initial:99") {
            sawInitial = true;
        }
        if (entry == "lua_event:99:go") {
            sawEvent = true;
        }
    }
    assert(sawHasModel);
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

    // virtual ?kaira/... URIs stay intact regardless of document_path or ResourceManager
    sys.JoinPath(out, "ui/hud.rml", "?kaira/templates/dialog.rml");
    assert(out == "?kaira/templates/dialog.rml");
    sys.JoinPath(out, "/abs/project/ui/hud.rml", "?kaira/check");
    assert(out == "?kaira/check");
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

void testBuiltinTemplatesRegistryAndFileInterface()
{
    const std::vector<std::string_view> expectedUris = {
        "?kaira/templates/dialog.rml",
        "?kaira/templates/confirm_modal.rml",
        "?kaira/templates/card.rml",
        "?kaira/templates/stat_chip.rml",
        "?kaira/templates/toast.rml",
    };

    for (const std::string_view uri : expectedUris) {
        const std::string_view content = lookupBuiltinUiTemplate(uri);
        assert(!content.empty());
        assert(content.find("<template ") != std::string_view::npos);
        assert(content.find("<head>") != std::string_view::npos);
        assert(content.find("<body>") != std::string_view::npos);
        assert(!builtinTemplateOverridePath(uri).empty());
    }
    assert(lookupBuiltinUiTemplate("?kaira/templates/missing.rml").empty());
    assert(builtinTemplateOverridePath("?kaira/templates/missing.rml").empty());

    RmlFileInterface fi;
    assert(fi.Open("?kaira/templates/missing.rml") == 0);
    assert(fi.Open("") == 0);

    const std::string_view expectedDialog = lookupBuiltinUiTemplate("?kaira/templates/dialog.rml");
    const Rml::FileHandle memHandle = fi.Open("?kaira/templates/dialog.rml");
    assert(memHandle != 0);
    assert(fi.Length(memHandle) == expectedDialog.size());
    assert(fi.Tell(memHandle) == 0);
    assert(fi.Seek(memHandle, 10, SEEK_SET));
    assert(fi.Tell(memHandle) == 10);
    assert(fi.Seek(memHandle, 5, SEEK_CUR));
    assert(fi.Tell(memHandle) == 15);
    assert(!fi.Seek(memHandle, -1, SEEK_SET));
    assert(!fi.Seek(memHandle, 1, SEEK_END));
    assert(fi.Seek(memHandle, 0, SEEK_SET));
    std::string roundTrip(expectedDialog.size(), '\0');
    assert(fi.Read(roundTrip.data(), roundTrip.size(), memHandle) == expectedDialog.size());
    assert(roundTrip == expectedDialog);
    fi.Close(memHandle);

    ScopedTempDir temp("kaira_rmlui_file_interface_test");
    const std::filesystem::path diskPath = temp.path / "sample.txt";
    writeTextFile(diskPath, "hello");
    const Rml::FileHandle fileHandle = fi.Open(diskPath.string());
    assert(fileHandle != 0);
    assert(fi.Length(fileHandle) == 5);
    std::string diskContent(5, '\0');
    assert(fi.Read(diskContent.data(), 5, fileHandle) == 5);
    assert(diskContent == "hello");
    fi.Close(fileHandle);
}

void testLayoutAndComponentClasses()
{
    UiContext ui;
    assert(UiContextInternal::initHeadless(ui, 800, 600));

    const std::string rml = R"rml(
<rml>
<head>
    <style>
        #override_vbox { gap: 22px; }
    </style>
</head>
<body>
    <div id="vbox" class="vbox">
        <div id="hbox" class="hbox"><span id="spacer" class="spacer"></span></div>
        <div id="center" class="center"></div>
        <div id="form" class="form-row">
            <label id="flabel" class="form-label">Name</label>
            <input id="finput" class="text" type="text" />
        </div>
        <div id="btns" class="btn-row"><button>OK</button></div>
        <div id="grid2" class="grid-2"><div id="g2a">A</div><div id="g2b">B</div></div>
        <div id="grid3" class="grid-3"><div id="g3a">A</div><div id="g3b">B</div><div id="g3c">C</div></div>
        <div id="scroll" class="scroll-y"></div>
        <div id="tight" class="vbox gap-tight pad-tight"></div>
        <div id="wide" class="vbox gap-wide pad-wide"></div>
        <div id="override_vbox" class="vbox"></div>
        <div id="card" class="card"></div>
        <div id="dialog" class="dialog">
            <div id="dbody" class="dialog-body"></div>
            <div id="dfooter" class="dialog-footer"></div>
        </div>
        <div id="backdrop" class="modal-backdrop"></div>
        <span id="badge_danger" class="badge danger">Err</span>
        <div id="divider" class="divider"></div>
        <div id="chip" class="stat-chip"><span class="stat-label">HP</span><span class="stat-value">100</span></div>
        <div id="toast_ok" class="toast ok">Saved</div>
    </div>
</body>
</rml>
)rml";

    const UiDocumentHandle handle = ui.loadDocumentFromMemory(rml, "layout.rml");
    assert(handle.isValid());
    UiContextInternal::update(ui);

    Rml::ElementDocument *doc = UiContextInternal::rawContext(ui)->GetDocument(0);
    assert(doc != nullptr);

    auto prop = [doc](const char *id, const char *name) -> std::string {
        Rml::Element *el = doc->GetElementById(id);
        assert(el != nullptr);
        const Rml::Property *p = el->GetProperty(name);
        assert(p != nullptr);
        return p->ToString();
    };

    assert(prop("vbox", "display") == "flex");
    assert(prop("vbox", "flex-direction") == "column");
    assert(prop("vbox", "row-gap") == "8px");
    assert(prop("hbox", "flex-direction") == "row");
    assert(prop("center", "justify-content") == "center");
    assert(prop("spacer", "flex-grow") == "1");
    assert(prop("form", "display") == "flex");
    assert(prop("flabel", "flex-basis") == "140px");
    assert(prop("finput", "flex-grow") == "1");
    assert(prop("btns", "justify-content") == "flex-end");
    assert(prop("g2a", "width") == "49%");
    assert(prop("g2a", "margin-right") == "2%");
    assert(prop("g2b", "margin-right") == "0px");
    assert(prop("g3a", "width") == "32%");
    assert(prop("g3c", "margin-right") == "0px");
    assert(prop("scroll", "overflow-y") == "auto");
    assert(prop("tight", "row-gap") == "4px");
    assert(prop("tight", "padding-top") == "6px");
    assert(prop("wide", "row-gap") == "16px");
    assert(prop("wide", "padding-top") == "18px");
    assert(prop("override_vbox", "row-gap") == "22px");
    assert(prop("card", "display") == "flex");
    assert(prop("dialog", "max-width") == "720px");
    assert(prop("dbody", "padding-top") == "14px");
    assert(prop("dfooter", "justify-content") == "flex-end");
    assert(prop("backdrop", "position") == "fixed");
    assert(prop("badge_danger", "border-top-left-radius") == "2px");
    assert(prop("divider", "height") == "1px");
    assert(prop("chip", "display") == "inline-flex");
    assert(prop("toast_ok", "border-left-width") == "3px");

    ui.clearDocuments();
    UiContextInternal::shutdown(ui);
}

void testBuiltinTemplateInstantiationAndOverride()
{
    ScopedTempDir temp("kaira_rmlui_template_override_test");
    const std::filesystem::path projectDefault = temp.path / "project_default";
    const std::filesystem::path projectOverride = temp.path / "project_override";

    const std::string docRml = R"rml(
<rml>
<head>
    <link type="text/template" href="?kaira/templates/dialog.rml" />
    <link type="text/template" href="?kaira/templates/confirm_modal.rml" />
    <link type="text/template" href="?kaira/templates/card.rml" />
    <link type="text/template" href="?kaira/templates/stat_chip.rml" />
    <link type="text/template" href="?kaira/templates/toast.rml" />
</head>
<body>
    <template src="kaira-dialog"><span id="dlg_child">InsideDialog</span></template>
    <template src="kaira-confirm-modal"><span id="modal_child">InsideModal</span></template>
    <template src="kaira-card"><span id="card_child">InsideCard</span></template>
    <template src="kaira-stat-chip"><span id="chip_child">InsideChip</span></template>
    <template src="kaira-toast"><span id="toast_child">InsideToast</span></template>
</body>
</rml>
)rml";

    writeTextFile(projectDefault / "ui" / "page.rml", docRml);
    writeTextFile(projectOverride / "ui" / "page.rml", docRml);
    writeTextFile(projectOverride / "kaira" / "templates" / "toast.rml", R"rml(
<template name="kaira-toast" content="kaira_toast_content">
<head>
</head>
<body>
    <div id="custom_override_toast" class="toast ok">
        <div id="kaira_toast_content"></div>
    </div>
</body>
</template>
)rml");

    UiContext ui;
    assert(UiContextInternal::initHeadless(ui, 800, 600));

    // memory document with relative sourceUrl still resolves ?kaira/templates/...
    const UiDocumentHandle memDoc = ui.loadDocumentFromMemory(docRml, "ui/inline.rml");
    assert(memDoc.isValid());
    UiContextInternal::update(ui);
    Rml::ElementDocument *rawMem = UiContextInternal::rawContext(ui)->GetDocument(0);
    assert(rawMem != nullptr);
    assert(rawMem->GetElementById("dlg_child") != nullptr);
    assert(rawMem->GetElementById("dlg_child")->GetParentNode()->IsClassSet("dialog-body"));
    assert(rawMem->GetElementById("modal_child") != nullptr);
    assert(rawMem->GetElementById("modal_child")->GetParentNode()->GetParentNode()->GetParentNode()->IsClassSet("modal-backdrop"));
    assert(rawMem->GetElementById("card_child")->GetParentNode()->IsClassSet("card"));
    assert(rawMem->GetElementById("chip_child")->GetParentNode()->IsClassSet("stat-chip"));
    assert(rawMem->GetElementById("toast_child")->GetParentNode()->IsClassSet("toast"));
    assert(rawMem->GetElementById("custom_override_toast") == nullptr);

    // file document with project override under kaira/templates/toast.rml
    ResourceManager resources;
    resources.setProjectRoot(projectOverride);
    ui.setResourceManager(&resources);
    const UiDocumentHandle overrideDoc = ui.loadDocumentFromFile("ui/page.rml");
    assert(overrideDoc.isValid());
    UiContextInternal::update(ui);
    Rml::ElementDocument *rawOverride = UiContextInternal::rawContext(ui)->GetDocument(1);
    assert(rawOverride != nullptr);
    assert(rawOverride->GetElementById("custom_override_toast") != nullptr);
    assert(rawOverride->GetElementById("toast_child") != nullptr);

    // switching back to a clean project root restores the embedded template
    resources.setProjectRoot(projectDefault);
    ui.setResourceManager(&resources);
    const UiDocumentHandle defaultDoc = ui.loadDocumentFromFile("ui/page.rml");
    assert(defaultDoc.isValid());
    UiContextInternal::update(ui);
    Rml::ElementDocument *rawDefault = UiContextInternal::rawContext(ui)->GetDocument(2);
    assert(rawDefault != nullptr);
    assert(rawDefault->GetElementById("custom_override_toast") == nullptr);
    assert(rawDefault->GetElementById("toast_child")->GetParentNode()->IsClassSet("toast"));

    ui.clearDocuments();
    ui.setResourceManager(nullptr);
    UiContextInternal::shutdown(ui);
}

void testBundledFallbackFontAndAlias()
{
    UiContext ui;
    assert(UiContextInternal::initHeadless(ui, 800, 600));
    assert(ui.hasFallbackFont());

    const UiDocumentHandle doc = ui.loadDocumentFromMemory("<rml><body><p id=\"msg\">Hello fallback</p></body></rml>", "fallback_test.rml");
    assert(doc.isValid());
    UiContextInternal::update(ui);

    Rml::ElementDocument *rawDoc = UiContextInternal::rawContext(ui)->GetDocument(0);
    assert(rawDoc != nullptr);
    Rml::Element *msg = rawDoc->GetElementById("msg");
    assert(msg != nullptr);
    assert(msg->GetFontFaceHandle() != 0);

    // optional system font discovery returns cleanly whether or not a host font is installed
    (void)ui.loadSystemFallbackFont(true);

    ui.clearDocuments();
    UiContextInternal::shutdown(ui);
    assert(!ui.hasFallbackFont());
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
    testBuiltinTemplatesRegistryAndFileInterface();
    testLayoutAndComponentClasses();
    testBuiltinTemplateInstantiationAndOverride();
    testBundledFallbackFontAndAlias();
    return 0;
}
