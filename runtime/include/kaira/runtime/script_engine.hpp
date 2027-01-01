// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/shared/camera2d.hpp"
#include "kaira/shared/components.hpp"
#include "kaira/shared/scene.hpp"

#include <entt.hpp>

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct lua_State;

namespace kaira::runtime
{

class AudioEngine;
class Input;
class PhysicsWorld2D;
class ResourceManager;
class RuntimeScene;
using ScriptComponent = shared::ScriptComponent;
class SignalDispatcher;
class TweenManager;
class UiContext;

/// severity level for messages emitted by `ScriptEngine`
enum class ScriptLogLevel {
    Info,
    Error,
};

/// supported editor/inspector types for exported Lua script properties
enum class ScriptPropertyType {
    Bool,
    Int,
    Float,
    Vec2,
    Vec4,
    Color,
    String,
};

/// metadata describing a single property declared in a Lua script's `exports` table
struct ScriptExportDescriptor {
    std::string name; ///< Lua key name inside `exports` and `props`
    std::string label; ///< optional display label override
    ScriptPropertyType type = ScriptPropertyType::Float; ///< inspector widget type
    shared::OverrideValue defaultValue; ///< default value used when no entity override exists
    bool hasMin = false; ///< true when `minValue` was specified
    bool hasMax = false; ///< true when `maxValue` was specified
    double minValue = 0.0; ///< minimum allowed numeric value
    double maxValue = 0.0; ///< maximum allowed numeric value
    bool hasStep = false; ///< true when `step` was specified
    double step = 0.1; ///< numeric step size for spinboxes
    std::vector<std::string> enumOptions; ///< optional allowed string values for combo boxes
    std::string assetHint; ///< optional asset filter hint (e.g. `"texture"`, `"audio"`, `"scene"`)
    bool hasOrder = false; ///< true when `order` was specified
    int order = 0; ///< optional explicit sort order in the inspector
};

/// result of inspecting a Lua script's `exports` table in a sandboxed VM
struct ScriptExportsResult {
    bool ok = false; ///< true when the script loaded and `exports` parsed cleanly
    std::string error; ///< human-readable error message when `ok` is false
    std::vector<ScriptExportDescriptor> exports; ///< deterministically sorted exported descriptors
};

/// inspects a Lua source string in a restricted VM and returns its `exports` descriptors without calling lifecycle hooks
[[nodiscard]] ScriptExportsResult extractScriptExports(const std::string &source, const std::string &chunkName = "<script>");

/// reads a Lua file from disk and inspects its `exports` descriptors
[[nodiscard]] ScriptExportsResult extractScriptExportsFromFile(const std::string &path);

/// Lua 5.4 scripting runtime that attaches isolated script environments to scene entities
class ScriptEngine
{
public:
    /// callback receiving script log output and runtime error messages
    using LogCallback = std::function<void(ScriptLogLevel level, const std::string &message)>;
    /// callback invoked when a Lua script flushes a queued scene switch or reload
    using SceneChangeHandler = std::function<bool(const std::string &resolvedPath, bool stopMusic, std::string *outError)>;
    /// callback returning the active 2D camera used to convert screen coordinates to world coordinates
    using CameraProvider = std::function<shared::Camera2D()>;

    ScriptEngine();
    ~ScriptEngine();

    ScriptEngine(const ScriptEngine &) = delete;
    ScriptEngine &operator=(const ScriptEngine &) = delete;

    /// initializes the Lua VM and registers core `scene`, `input`, `physics`, `tween`, `ui`, `audio`, and `log` modules
    bool init();
    /// tears down all script instances and closes the Lua VM
    void shutdown();

    /// returns true when the Lua VM is initialized
    [[nodiscard]] bool isInitialized() const
    {
        return m_lua != nullptr;
    }

    /// sets the callback invoked for `log(...)`, `print(...)`, and Lua errors
    void setLogCallback(LogCallback callback);
    /// binds the optional read-only input view exposed to Lua scripts
    void setInput(const Input *input);
    /// binds the optional active camera provider used by `input.getMouseWorldPosition()`
    void setCameraProvider(CameraProvider provider);
    /// binds the optional physics world exposed to Lua scripts and entity velocity methods
    void setPhysics(PhysicsWorld2D *physics);
    /// binds the optional signal dispatcher exposed to Lua `entity:connect`, `entity:disconnect`, and `entity:emit`
    void setSignalDispatcher(SignalDispatcher *dispatcher);
    /// binds the optional tween manager exposed to Lua `tween.create()`
    void setTweenManager(TweenManager *tweens);
    /// binds the optional UI context exposed to Lua's `ui` module
    void setUiContext(UiContext *ui);
    /// binds the optional audio engine exposed to Lua's `audio` module
    void setAudioEngine(AudioEngine *audio);
    /// binds the optional resource manager used to resolve relative asset paths in Lua modules
    void setResourceManager(ResourceManager *resources);
    /// binds the optional handler used by `scene.change()` and `scene.reload()` (defaults to `RuntimeScene::loadFromFile`)
    void setSceneChangeHandler(SceneChangeHandler handler);
    /// sets the project root directory used to resolve relative `ScriptComponent::scriptPath` values
    void setBasePath(std::string basePath);
    /// returns the current project root directory for relative script paths
    [[nodiscard]] const std::string &basePath() const
    {
        return m_basePath;
    }

    /// instantiates scripts for all entities in `scene` that carry a `ScriptComponent`, binds authored signal connections, and calls `onReady()`
    void bindScene(RuntimeScene &scene);
    /// binds all authored `SignalConnectionsComponent` entries in `scene` into the active `SignalDispatcher`
    void bindSignalConnections(RuntimeScene &scene);
    /// spawns a `.kscene` prefab into the active scene, initializes its physics/animations/scripts/signals, and calls `onReady()`
    entt::entity spawnPrefab(const std::string &path,
                             const shared::Transform2D &rootTransform = {},
                             bool applyRootTransform = false,
                             shared::EntityId parentId = shared::kInvalidEntityId);
    /// creates a new empty entity in the active scene and returns its handle (or `entt::null` if no scene is active)
    entt::entity createEntity(const std::string &name = {}, const shared::Transform2D &transform = {}, shared::EntityId parentId = shared::kInvalidEntityId);
    /// attaches or replaces `component` on `entity` in the active scene and synchronizes dependent runtime subsystems
    bool addComponent(entt::entity entity, const shared::ComponentData &component);
    /// removes the component identified by `typeName` (snake_case) from `entity` and tears down dependent runtime state
    bool removeComponent(entt::entity entity, std::string_view typeName);
    /// returns true when `entity` in the active scene carries the component identified by `typeName` (snake_case)
    [[nodiscard]] bool hasComponent(entt::entity entity, std::string_view typeName) const;
    /// queues `entity` and its descendant subtree for deferred destruction at the end of the current tick
    void queueDestroy(entt::entity entity);
    /// destroys all queued entities, invoking `onDestroy()`, disconnecting signals, and removing physics bodies
    void flushPendingDestroys();
    /// returns true when `entity` is currently queued for deferred destruction
    [[nodiscard]] bool isPendingDestroy(entt::entity entity) const;
    /// queues switching to `path` (resolved against `ResourceManager` or `basePath`) at the end of the current tick
    bool requestSceneChange(const std::string &path, bool stopMusic = true);
    /// queues reloading the active scene from `RuntimeScene::sourcePath()` at the end of the current tick
    bool requestSceneReload(bool stopMusic = true);
    /// executes a queued scene change or reload if one is pending
    void flushPendingSceneChange();
    /// returns true when a scene change or reload is currently queued
    [[nodiscard]] bool hasPendingSceneChange() const
    {
        return !m_pendingScenePath.empty();
    }
    /// calls `onDestroy()` on all active script instances and releases their Lua references
    void clearScene();

    /// loads and executes a Lua script string for `entity`, returning true on success
    bool loadScriptString(RuntimeScene &scene, entt::entity entity, const std::string &source, const std::string &chunkName = "<script>");

    /// sets a live exported property value in `entity`'s Lua `props` table; returns false if the entity has no active script
    bool setEntityProperty(entt::entity entity, std::string_view name, const shared::OverrideValue &value);

    /// invokes `onUpdate(dt)` on every active script instance
    void update(double deltaTime);
    /// invokes `onFixedUpdate(fixedDt)` on every active script instance
    void fixedUpdate(double fixedDeltaTime);

    /// returns the number of currently bound script instances
    [[nodiscard]] std::size_t activeScriptCount() const
    {
        return m_instances.size();
    }

private:
    struct ScriptInstance {
        entt::entity entity = entt::null;
        int envRef = -1;
        bool readyCalled = false;
    };

    void logMessage(ScriptLogLevel level, const std::string &message) const;
    void disconnectLuaSignals();
    void releaseLuaTweenCallbacks();
    void releaseLuaUiListeners();
    [[nodiscard]] std::string resolvePrefabPath(const std::string &path) const;
    void bindSignalConnectionsForEntities(RuntimeScene &scene, std::span<const entt::entity> entities);
    void bindSpawnedEntities(RuntimeScene &scene, std::span<const entt::entity> entities);
    void detachScript(entt::entity entity);
    void syncEntityPhysics(entt::entity entity, bool useParentOwner);
    bool loadAndBindScript(RuntimeScene &scene, entt::entity entity, const ScriptComponent &script);
    int createEntityEnvironment(RuntimeScene &scene, entt::entity entity, const std::vector<shared::ScriptProperty> *overrides = nullptr);
    bool callLifecycle(const ScriptInstance &instance, const char *functionName, int argCount, double argValue = 0.0);
    bool createInstanceFromResult(RuntimeScene &scene, entt::entity entity, int envRef, bool invokeReady = true);

    lua_State *m_lua = nullptr;
    RuntimeScene *m_scene = nullptr;
    const Input *m_input = nullptr;
    PhysicsWorld2D *m_physics = nullptr;
    SignalDispatcher *m_signals = nullptr;
    TweenManager *m_tweens = nullptr;
    UiContext *m_ui = nullptr;
    AudioEngine *m_audio = nullptr;
    ResourceManager *m_resources = nullptr;
    std::string m_basePath;
    LogCallback m_logCallback;
    CameraProvider m_cameraProvider;
    std::unordered_map<entt::entity, ScriptInstance> m_instances;
    std::unordered_set<std::uint64_t> m_luaSignalConnections;
    std::unordered_set<int> m_luaTweenRefs;
    std::unordered_map<std::uint64_t, int> m_luaUiEventRefs;
    std::vector<entt::entity> m_pendingDestroys;
    std::unordered_set<entt::entity> m_pendingDestroySet;
    SceneChangeHandler m_sceneChangeHandler;
    std::string m_pendingScenePath;
    bool m_pendingSceneStopMusic = true;
    int m_sceneChangeDepth = 0;
};

} // namespace kaira::runtime
