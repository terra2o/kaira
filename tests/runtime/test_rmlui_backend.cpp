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

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

using namespace kaira::runtime;

namespace
{

void requireImpl(bool condition, const char *expression, int line)
{
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << '\n';
        std::abort();
    }
}

#define REQUIRE(expr) requireImpl(static_cast<bool>(expr), #expr, __LINE__)

void testUiContextDefaults()
{
    UiContext ui;
    REQUIRE(!ui.isInitialized());
    REQUIRE(!ui.loadDocumentFromMemory("<rml><body>hi</body></rml>").isValid());
    REQUIRE(!ui.loadDocumentFromFile("missing.rml").isValid());
    REQUIRE(!ui.unloadDocument(UiDocumentHandle{}));
    REQUIRE(!ui.setDocumentVisible(UiDocumentHandle{}, true));
    REQUIRE(!ui.loadFontFaceFromFile("missing.ttf"));
    REQUIRE(!ui.loadSystemFallbackFont());
    REQUIRE(!ui.hasFallbackFont());
    REQUIRE(!ui.createDataModel("hud"));
    REQUIRE(!ui.hasDataModel("hud"));
    REQUIRE(!ui.setDataModelValue("hud", "score", std::int64_t{10}));
    REQUIRE(!ui.getDataModelValue("hud", "score").has_value());
    REQUIRE(!ui.bindDataModelEvent("hud", "start_game"));
    REQUIRE(!ui.removeDataModel("hud"));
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
        REQUIRE(name == "ping");
        REQUIRE(args.size() == 2);
        REQUIRE(std::get<std::int64_t>(args[0]) == 7);
        REQUIRE(std::get<std::string>(args[1]) == "ok");
        seen.emplace_back("ui_listener");
        REQUIRE(ui.unsubscribeEvent(selfUnsubId));
    });
    REQUIRE(selfUnsubId != kInvalidUiEventSubscriptionId);

    const SignalConnectionId sigId = signals.connect(kUiSignalEmitterId, "ping", [&](std::span<const SignalArg> args) {
        REQUIRE(args.size() == 2);
        REQUIRE(std::get<std::int64_t>(args[0]) == 7);
        REQUIRE(std::get<std::string>(args[1]) == "ok");
        seen.emplace_back("signal");
    });
    REQUIRE(sigId != kInvalidSignalConnectionId);

    const UiValue payload[] = {std::int64_t{7}, std::string("ok")};
    ui.emitEvent("ping", payload);
    REQUIRE(seen.size() == 2);
    REQUIRE(seen[0] == "ui_listener");
    REQUIRE(seen[1] == "signal");

    seen.clear();
    ui.emitEvent("ping", payload);
    REQUIRE(seen.size() == 1);
    REQUIRE(seen[0] == "signal");

    ui.setSignalDispatcher(nullptr);
    signals.clear();
}

void testHeadlessDataModelAndLuaBridge()
{
    UiContext ui;
    REQUIRE(UiContextInternal::initHeadless(ui, 800, 600));
    REQUIRE(ui.isInitialized());

    SignalDispatcher signals;
    ui.setSignalDispatcher(&signals);

    REQUIRE(ui.createDataModel("hud"));
    REQUIRE(ui.hasDataModel("hud"));
    REQUIRE(!ui.createDataModel("hud"));
    REQUIRE(ui.setDataModelValue("hud", "score", std::int64_t{42}));
    REQUIRE(ui.setDataModelValue("hud", "label", std::string("Ready")));

    std::int64_t signalScore = -1;
    std::string signalTag;
    const SignalConnectionId sigId = signals.connect(kUiSignalEmitterId, "start_game", [&](std::span<const SignalArg> args) {
        REQUIRE(args.size() == 2);
        signalScore = std::get<std::int64_t>(args[0]);
        signalTag = std::get<std::string>(args[1]);
    });
    REQUIRE(sigId != kInvalidSignalConnectionId);

    int localCallbackCalls = 0;
    REQUIRE(ui.bindDataModelEvent("hud", "start_game", [&](std::string_view name, std::span<const UiValue> args) {
        REQUIRE(name == "start_game");
        REQUIRE(args.size() == 2);
        ++localCallbackCalls;
    }));
    // re-binding should be idempotent and replace the optional local callback
    REQUIRE(ui.bindDataModelEvent("hud", "start_game", [&](std::string_view /*name*/, std::span<const UiValue> /*args*/) {
        localCallbackCalls += 10;
    }));

    ScriptEngine scripts;
    REQUIRE(scripts.init());
    scripts.setUiContext(&ui);
    std::vector<std::string> logs;
    scripts.setLogCallback([&](ScriptLogLevel /*level*/, const std::string &msg) {
        logs.push_back(msg);
    });

    kaira::shared::Scene sharedScene;
    auto &actor = sharedScene.createEntity("HudController");
    kaira::runtime::RuntimeScene runtimeScene;
    REQUIRE(runtimeScene.instantiate(sharedScene));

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
    REQUIRE(loaded);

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
    REQUIRE(docHandle.isValid());
    UiContextInternal::update(ui);

    Rml::Context *ctx = UiContextInternal::rawContext(ui);
    REQUIRE(ctx != nullptr);
    REQUIRE(ctx->GetNumDocuments() == 1);
    Rml::ElementDocument *doc = ctx->GetDocument(0);
    REQUIRE(doc != nullptr);

    Rml::Element *scoreEl = doc->GetElementById("score");
    REQUIRE(scoreEl != nullptr);
    REQUIRE(scoreEl->GetInnerRML() == "99");

    Rml::Element *playBtn = doc->GetElementById("play");
    REQUIRE(playBtn != nullptr);
    playBtn->Click();
    UiContextInternal::update(ui);

    REQUIRE(localCallbackCalls == 10);
    REQUIRE(signalScore == 99);
    REQUIRE(signalTag == "go");
    REQUIRE(std::get<std::int64_t>(*ui.getDataModelValue("hud", "score")) == 100);
    REQUIRE(scoreEl->GetInnerRML() == "100");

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
    REQUIRE(sawHasModel);
    REQUIRE(sawInitial);
    REQUIRE(sawEvent);

    // clearScene must drop Lua ui.on subscriptions without tearing down C++-owned models/documents
    scripts.clearScene();
    logs.clear();
    playBtn->Click();
    REQUIRE(logs.empty());
    REQUIRE(ui.hasDataModel("hud"));

    scripts.shutdown();
    REQUIRE(ui.unloadDocument(docHandle));
    REQUIRE(ui.removeDataModel("hud"));
    REQUIRE(!ui.hasDataModel("hud"));
    ui.setSignalDispatcher(nullptr);
    signals.clear();
    UiContextInternal::shutdown(ui);
    REQUIRE(!ui.isInitialized());
}

void testKeyAndMouseMapping()
{
    REQUIRE(toRmlKeyIdentifier(KeyCode::A) == Rml::Input::KI_A);
    REQUIRE(toRmlKeyIdentifier(KeyCode::Escape) == Rml::Input::KI_ESCAPE);
    REQUIRE(toRmlKeyIdentifier(KeyCode::Enter) == Rml::Input::KI_RETURN);
    REQUIRE(toRmlKeyIdentifier(KeyCode::F12) == Rml::Input::KI_F12);
    REQUIRE(toRmlKeyIdentifier(KeyCode::Unknown) == Rml::Input::KI_UNKNOWN);

    REQUIRE(toRmlMouseButton(MouseButton::Left) == 0);
    REQUIRE(toRmlMouseButton(MouseButton::Right) == 1);
    REQUIRE(toRmlMouseButton(MouseButton::Middle) == 2);
    REQUIRE(toRmlMouseButton(MouseButton::X1) == -1);
}

void testScissorClamping()
{
    const auto inside = clampUiScissorRect(10, 20, 100, 50, 800, 600);
    REQUIRE(inside.x == 10 && inside.y == 20 && inside.width == 100 && inside.height == 50);

    const auto clipped = clampUiScissorRect(-20, -10, 120, 80, 100, 60);
    REQUIRE(clipped.x == 0 && clipped.y == 0 && clipped.width == 100 && clipped.height == 60);

    const auto outside = clampUiScissorRect(900, 700, 50, 50, 800, 600);
    REQUIRE(outside.x == 800 && outside.y == 600 && outside.width == 0 && outside.height == 0);

    const auto empty = clampUiScissorRect(10, 10, 0, 50, 800, 600);
    REQUIRE(empty.width == 0 && empty.height == 0);

    const auto zeroExtent = clampUiScissorRect(0, 0, 100, 100, 0, 0);
    REQUIRE(zeroExtent.width == 0 && zeroExtent.height == 0);
}

void testSystemInterface()
{
    RmlSystemInterface sys;
    const double t0 = sys.GetElapsedTime();
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    const double t1 = sys.GetElapsedTime();
    REQUIRE(t0 >= 0.0);
    REQUIRE(t1 >= t0);
    REQUIRE(sys.LogMessage(Rml::Log::LT_INFO, "rmlui backend test message"));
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
    REQUIRE(out.is_open());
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
    REQUIRE(out == "/usr/share/fonts/test.ttf");

    sys.JoinPath(out, "ui/hud.rml", "../shared/theme.rcss");
    REQUIRE(out == (fakeRoot / "shared" / "theme.rcss").lexically_normal().generic_string());

    sys.JoinPath(out, "", "ui/menu.rml");
    REQUIRE(out == (fakeRoot / "ui" / "menu.rml").lexically_normal().generic_string());

    sys.JoinPath(out, "/abs/project/ui/hud.rml", "hud.rcss");
    REQUIRE(out == "/abs/project/ui/hud.rcss");

    sys.JoinPath(out, "/abs/project/ui/hud.rml", "");
    REQUIRE(out.empty());

    // virtual ?kaira/... URIs stay intact regardless of document_path or ResourceManager
    sys.JoinPath(out, "ui/hud.rml", "?kaira/templates/dialog.rml");
    REQUIRE(out == "?kaira/templates/dialog.rml");
    sys.JoinPath(out, "/abs/project/ui/hud.rml", "?kaira/check");
    REQUIRE(out == "?kaira/check");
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
    REQUIRE(UiContextInternal::initHeadless(ui, 800, 600));

    // load relative document and verify both sibling and parent-dir stylesheets applied
    const UiDocumentHandle docA = ui.loadDocumentFromFile("ui/hud.rml");
    REQUIRE(docA.isValid());
    UiContextInternal::update(ui);

    Rml::Context *ctx = UiContextInternal::rawContext(ui);
    REQUIRE(ctx != nullptr);
    Rml::ElementDocument *rawDocA = ctx->GetDocument(0);
    REQUIRE(rawDocA != nullptr);
    Rml::Element *panel = rawDocA->GetElementById("panel");
    Rml::Element *title = rawDocA->GetElementById("title");
    REQUIRE(panel != nullptr && title != nullptr);
    const Rml::Property *widthProp = panel->GetProperty("width");
    const Rml::Property *heightProp = title->GetProperty("height");
    REQUIRE(widthProp != nullptr && widthProp->ToString() == "320px");
    REQUIRE(heightProp != nullptr && heightProp->ToString() == "48px");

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
    REQUIRE(memDoc.isValid());
    UiContextInternal::update(ui);
    Rml::ElementDocument *rawMemDoc = ctx->GetDocument(1);
    REQUIRE(rawMemDoc != nullptr);
    Rml::Element *memTitle = rawMemDoc->GetElementById("title");
    REQUIRE(memTitle != nullptr);
    const Rml::Property *memHeight = memTitle->GetProperty("height");
    REQUIRE(memHeight != nullptr && memHeight->ToString() == "48px");

    // absolute path still works even when projectRoot points elsewhere
    const std::filesystem::path absDocPath = projectB / "ui" / "hud.rml";
    const UiDocumentHandle absDoc = ui.loadDocumentFromFile(absDocPath.string());
    REQUIRE(absDoc.isValid());
    REQUIRE(ui.unloadDocument(absDoc));

    // switching projectRoot immediately affects subsequent loads without re-attaching
    resources.setProjectRoot(projectB);
    const UiDocumentHandle docB = ui.loadDocumentFromFile("ui/hud.rml");
    REQUIRE(docB.isValid());
    UiContextInternal::update(ui);
    Rml::ElementDocument *rawDocB = ctx->GetDocument(2);
    REQUIRE(rawDocB != nullptr);
    Rml::Element *titleB = rawDocB->GetElementById("title");
    REQUIRE(titleB != nullptr && titleB->GetInnerRML() == "Project B");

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
        REQUIRE(!ec);
        const bool fontOk = ui.loadFontFaceFromFile(relFontPath);
        REQUIRE(fontOk);
        const bool absFontOk = ui.loadFontFaceFromFile(systemFont.string(), true);
        REQUIRE(absFontOk);
    }

    ScriptEngine scripts;
    REQUIRE(scripts.init());
    scripts.setUiContext(&ui);
    kaira::shared::Scene sharedScene;
    auto &actor = sharedScene.createEntity("Loader");
    RuntimeScene runtimeScene;
    REQUIRE(runtimeScene.instantiate(sharedScene));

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
    REQUIRE(scriptOk);
    bool sawLuaOk = false;
    for (const auto &entry : logs) {
        if (entry == "lua_load:true:true") {
            sawLuaOk = true;
        }
    }
    REQUIRE(sawLuaOk);

    scripts.shutdown();
    ui.clearDocuments();
    ui.setResourceManager(nullptr);
    REQUIRE(!ui.loadDocumentFromFile("ui/hud.rml").isValid());
    UiContextInternal::shutdown(ui);
}

void testBuiltinUiIcons()
{
    BuiltinUiIcon icon;
    REQUIRE(!generateBuiltinUiIcon("?kaira/unknown", icon));
    REQUIRE(!generateBuiltinUiIcon("icons/foo.png", icon));

    for (const char *name : {"?kaira/check", "?kaira/radio_dot", "?kaira/chevron_down"}) {
        const bool ok = generateBuiltinUiIcon(name, icon);
        REQUIRE(ok);
        REQUIRE(icon.width == 24 && icon.height == 24);
        REQUIRE(icon.rgbaPremultiplied.size() == 24u * 24u * 4u);

        // corners must stay transparent
        REQUIRE(icon.rgbaPremultiplied[3] == 0);
        // premultiplied invariant: rgb <= alpha
        bool sawOpaque = false;
        for (size_t i = 0; i < icon.rgbaPremultiplied.size(); i += 4) {
            const uint8_t r = icon.rgbaPremultiplied[i + 0];
            const uint8_t g = icon.rgbaPremultiplied[i + 1];
            const uint8_t b = icon.rgbaPremultiplied[i + 2];
            const uint8_t a = icon.rgbaPremultiplied[i + 3];
            REQUIRE(r <= a && g <= a && b <= a);
            if (a > 200) {
                sawOpaque = true;
            }
        }
        REQUIRE(sawOpaque);
    }
}

void testDefaultThemeCascadeAndToggle()
{
    UiContext ui;
    REQUIRE(ui.defaultThemeEnabled());
    REQUIRE(UiContextInternal::initHeadless(ui, 800, 600));

    // bare button gets Kaira default theme styling
    const std::string bareRml = R"rml(
<rml>
<body>
    <button id="ok">OK</button>
</body>
</rml>
)rml";
    const UiDocumentHandle bareDoc = ui.loadDocumentFromMemory(bareRml, "bare.rml");
    REQUIRE(bareDoc.isValid());
    UiContextInternal::update(ui);

    Rml::Context *ctx = UiContextInternal::rawContext(ui);
    REQUIRE(ctx != nullptr);
    Rml::Element *bareBtn = ctx->GetDocument(0)->GetElementById("ok");
    REQUIRE(bareBtn != nullptr);
    const Rml::Property *padTop = bareBtn->GetProperty("padding-top");
    REQUIRE(padTop != nullptr && padTop->ToString() == "6px");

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
    REQUIRE(overrideDoc.isValid());
    UiContextInternal::update(ui);
    Rml::Element *customBtn = ctx->GetDocument(1)->GetElementById("custom");
    REQUIRE(customBtn != nullptr);
    const Rml::Property *overridePad = customBtn->GetProperty("padding-top");
    REQUIRE(overridePad != nullptr && overridePad->ToString() == "19px");

    // custom base stylesheet replaces default until cleared
    ui.setBaseStyleSheet("button { padding-top: 11px; }");
    const UiDocumentHandle customBaseDoc = ui.loadDocumentFromMemory(bareRml, "custom_base.rml");
    REQUIRE(customBaseDoc.isValid());
    UiContextInternal::update(ui);
    Rml::Element *customBaseBtn = ctx->GetDocument(2)->GetElementById("ok");
    REQUIRE(customBaseBtn != nullptr);
    const Rml::Property *basePad = customBaseBtn->GetProperty("padding-top");
    REQUIRE(basePad != nullptr && basePad->ToString() == "11px");

    ui.setBaseStyleSheet("");
    // disabling default theme via Lua ui.setDefaultTheme(false) applies to newly loaded documents
    ScriptEngine scripts;
    REQUIRE(scripts.init());
    scripts.setUiContext(&ui);
    kaira::shared::Scene sharedScene;
    auto &actor = sharedScene.createEntity("ThemeToggle");
    RuntimeScene runtimeScene;
    REQUIRE(runtimeScene.instantiate(sharedScene));
    const bool ok = scripts.loadScriptString(runtimeScene, runtimeScene.findEntity(actor.id), "function onReady() ui.setDefaultTheme(false) end", "theme.lua");
    REQUIRE(ok);
    REQUIRE(!ui.defaultThemeEnabled());

    const UiDocumentHandle unthemedDoc = ui.loadDocumentFromMemory(bareRml, "unthemed.rml");
    REQUIRE(unthemedDoc.isValid());
    UiContextInternal::update(ui);
    Rml::Element *unthemedBtn = ctx->GetDocument(3)->GetElementById("ok");
    REQUIRE(unthemedBtn != nullptr);
    const Rml::Property *unthemedPad = unthemedBtn->GetProperty("padding-top");
    REQUIRE(unthemedPad != nullptr && unthemedPad->ToString() == "0px");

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
        REQUIRE(!content.empty());
        REQUIRE(content.find("<template ") != std::string_view::npos);
        REQUIRE(content.find("<head>") != std::string_view::npos);
        REQUIRE(content.find("<body>") != std::string_view::npos);
        REQUIRE(!builtinTemplateOverridePath(uri).empty());
    }
    REQUIRE(lookupBuiltinUiTemplate("?kaira/templates/missing.rml").empty());
    REQUIRE(builtinTemplateOverridePath("?kaira/templates/missing.rml").empty());

    RmlFileInterface fi;
    REQUIRE(fi.Open("?kaira/templates/missing.rml") == 0);
    REQUIRE(fi.Open("") == 0);

    const std::string_view expectedDialog = lookupBuiltinUiTemplate("?kaira/templates/dialog.rml");
    const Rml::FileHandle memHandle = fi.Open("?kaira/templates/dialog.rml");
    REQUIRE(memHandle != 0);
    REQUIRE(fi.Length(memHandle) == expectedDialog.size());
    REQUIRE(fi.Tell(memHandle) == 0);
    REQUIRE(fi.Seek(memHandle, 10, SEEK_SET));
    REQUIRE(fi.Tell(memHandle) == 10);
    REQUIRE(fi.Seek(memHandle, 5, SEEK_CUR));
    REQUIRE(fi.Tell(memHandle) == 15);
    REQUIRE(!fi.Seek(memHandle, -1, SEEK_SET));
    REQUIRE(!fi.Seek(memHandle, 1, SEEK_END));
    REQUIRE(fi.Seek(memHandle, 0, SEEK_SET));
    std::string roundTrip(expectedDialog.size(), '\0');
    REQUIRE(fi.Read(roundTrip.data(), roundTrip.size(), memHandle) == expectedDialog.size());
    REQUIRE(roundTrip == expectedDialog);
    fi.Close(memHandle);

    ScopedTempDir temp("kaira_rmlui_file_interface_test");
    const std::filesystem::path diskPath = temp.path / "sample.txt";
    writeTextFile(diskPath, "hello");
    const Rml::FileHandle fileHandle = fi.Open(diskPath.string());
    REQUIRE(fileHandle != 0);
    REQUIRE(fi.Length(fileHandle) == 5);
    std::string diskContent(5, '\0');
    REQUIRE(fi.Read(diskContent.data(), 5, fileHandle) == 5);
    REQUIRE(diskContent == "hello");
    fi.Close(fileHandle);
}

void testLayoutAndComponentClasses()
{
    UiContext ui;
    REQUIRE(UiContextInternal::initHeadless(ui, 800, 600));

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
    REQUIRE(handle.isValid());
    UiContextInternal::update(ui);

    Rml::ElementDocument *doc = UiContextInternal::rawContext(ui)->GetDocument(0);
    REQUIRE(doc != nullptr);

    auto prop = [doc](const char *id, const char *name) -> std::string {
        Rml::Element *el = doc->GetElementById(id);
        REQUIRE(el != nullptr);
        const Rml::Property *p = el->GetProperty(name);
        REQUIRE(p != nullptr);
        return p->ToString();
    };

    REQUIRE(prop("vbox", "display") == "flex");
    REQUIRE(prop("vbox", "flex-direction") == "column");
    REQUIRE(prop("vbox", "row-gap") == "8px");
    REQUIRE(prop("hbox", "flex-direction") == "row");
    REQUIRE(prop("center", "justify-content") == "center");
    REQUIRE(prop("spacer", "flex-grow") == "1");
    REQUIRE(prop("form", "display") == "flex");
    REQUIRE(prop("flabel", "flex-basis") == "140px");
    REQUIRE(prop("finput", "flex-grow") == "1");
    REQUIRE(prop("btns", "justify-content") == "flex-end");
    REQUIRE(prop("g2a", "width") == "49%");
    REQUIRE(prop("g2a", "margin-right") == "2%");
    REQUIRE(prop("g2b", "margin-right") == "0px");
    REQUIRE(prop("g3a", "width") == "32%");
    REQUIRE(prop("g3c", "margin-right") == "0px");
    REQUIRE(prop("scroll", "overflow-y") == "auto");
    REQUIRE(prop("tight", "row-gap") == "4px");
    REQUIRE(prop("tight", "padding-top") == "6px");
    REQUIRE(prop("wide", "row-gap") == "16px");
    REQUIRE(prop("wide", "padding-top") == "18px");
    REQUIRE(prop("override_vbox", "row-gap") == "22px");
    REQUIRE(prop("card", "display") == "flex");
    REQUIRE(prop("dialog", "max-width") == "720px");
    REQUIRE(prop("dbody", "padding-top") == "14px");
    REQUIRE(prop("dfooter", "justify-content") == "flex-end");
    REQUIRE(prop("backdrop", "position") == "fixed");
    REQUIRE(prop("badge_danger", "border-top-left-radius") == "2px");
    REQUIRE(prop("divider", "height") == "1px");
    REQUIRE(prop("chip", "display") == "inline-flex");
    REQUIRE(prop("toast_ok", "border-left-width") == "3px");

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
    REQUIRE(UiContextInternal::initHeadless(ui, 800, 600));

    // memory document with relative sourceUrl still resolves ?kaira/templates/...
    const UiDocumentHandle memDoc = ui.loadDocumentFromMemory(docRml, "ui/inline.rml");
    REQUIRE(memDoc.isValid());
    UiContextInternal::update(ui);
    Rml::ElementDocument *rawMem = UiContextInternal::rawContext(ui)->GetDocument(0);
    REQUIRE(rawMem != nullptr);
    REQUIRE(rawMem->GetElementById("dlg_child") != nullptr);
    REQUIRE(rawMem->GetElementById("dlg_child")->GetParentNode()->IsClassSet("dialog-body"));
    REQUIRE(rawMem->GetElementById("modal_child") != nullptr);
    REQUIRE(rawMem->GetElementById("modal_child")->GetParentNode()->GetParentNode()->GetParentNode()->IsClassSet("modal-backdrop"));
    REQUIRE(rawMem->GetElementById("card_child")->GetParentNode()->IsClassSet("card"));
    REQUIRE(rawMem->GetElementById("chip_child")->GetParentNode()->IsClassSet("stat-chip"));
    REQUIRE(rawMem->GetElementById("toast_child")->GetParentNode()->IsClassSet("toast"));
    REQUIRE(rawMem->GetElementById("custom_override_toast") == nullptr);

    // file document with project override under kaira/templates/toast.rml
    ResourceManager resources;
    resources.setProjectRoot(projectOverride);
    ui.setResourceManager(&resources);
    const UiDocumentHandle overrideDoc = ui.loadDocumentFromFile("ui/page.rml");
    REQUIRE(overrideDoc.isValid());
    UiContextInternal::update(ui);
    Rml::ElementDocument *rawOverride = UiContextInternal::rawContext(ui)->GetDocument(1);
    REQUIRE(rawOverride != nullptr);
    REQUIRE(rawOverride->GetElementById("custom_override_toast") != nullptr);
    REQUIRE(rawOverride->GetElementById("toast_child") != nullptr);

    // switching back to a clean project root restores the embedded template
    resources.setProjectRoot(projectDefault);
    ui.setResourceManager(&resources);
    const UiDocumentHandle defaultDoc = ui.loadDocumentFromFile("ui/page.rml");
    REQUIRE(defaultDoc.isValid());
    UiContextInternal::update(ui);
    Rml::ElementDocument *rawDefault = UiContextInternal::rawContext(ui)->GetDocument(2);
    REQUIRE(rawDefault != nullptr);
    REQUIRE(rawDefault->GetElementById("custom_override_toast") == nullptr);
    REQUIRE(rawDefault->GetElementById("toast_child")->GetParentNode()->IsClassSet("toast"));

    ui.clearDocuments();
    ui.setResourceManager(nullptr);
    UiContextInternal::shutdown(ui);
}

void testBundledFallbackFontAndAlias()
{
    UiContext ui;
    REQUIRE(UiContextInternal::initHeadless(ui, 800, 600));
    REQUIRE(ui.hasFallbackFont());

    const UiDocumentHandle doc = ui.loadDocumentFromMemory("<rml><body><p id=\"msg\">Hello fallback</p></body></rml>", "fallback_test.rml");
    REQUIRE(doc.isValid());
    UiContextInternal::update(ui);

    Rml::ElementDocument *rawDoc = UiContextInternal::rawContext(ui)->GetDocument(0);
    REQUIRE(rawDoc != nullptr);
    Rml::Element *msg = rawDoc->GetElementById("msg");
    REQUIRE(msg != nullptr);
    REQUIRE(msg->GetFontFaceHandle() != 0);

    // optional system font discovery returns cleanly whether or not a host font is installed
    (void)ui.loadSystemFallbackFont(true);

    ui.clearDocuments();
    UiContextInternal::shutdown(ui);
    REQUIRE(!ui.hasFallbackFont());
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
