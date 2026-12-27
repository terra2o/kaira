// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/shared/math.hpp"
#include "kaira/shared/scene.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

namespace kaira::runtime
{

/// wrapper identifying an entity reference argument inside a signal payload
struct SignalEntityRef {
    shared::EntityId id = shared::kInvalidEntityId; ///< referenced entity id
};

/// value-typed argument passed through `SignalDispatcher::emitSignal`
using SignalArg = std::variant<std::monostate, bool, std::int64_t, double, shared::Vec2, shared::Vec4, std::string, SignalEntityRef>;

/// unique handle identifying a registered signal connection
using SignalConnectionId = std::uint64_t;

/// sentinel value returned when a signal connection fails
inline constexpr SignalConnectionId kInvalidSignalConnectionId = 0;

/// per-entity signal dispatcher shared by C++ runtime systems and Lua scripts
class SignalDispatcher
{
public:
    /// callback invoked when a connected signal is emitted
    using Callback = std::function<void(std::span<const SignalArg> args)>;
    /// optional callback invoked when a connection is removed or cleared
    using CleanupCallback = std::function<void(SignalConnectionId id)>;
    /// optional callback receiving runtime diagnostics (e.g. recursion limit errors)
    using ErrorCallback = std::function<void(const std::string &message)>;

    SignalDispatcher() = default;
    ~SignalDispatcher();

    SignalDispatcher(const SignalDispatcher &) = delete;
    SignalDispatcher &operator=(const SignalDispatcher &) = delete;

    /// registers a callback for `signal` emitted by `emitter`, optionally owned by `listener`
    SignalConnectionId connect(shared::EntityId emitter,
                               std::string_view signal,
                               Callback callback,
                               shared::EntityId listener = shared::kInvalidEntityId,
                               CleanupCallback cleanup = {});

    /// removes the connection identified by `id`; returns true if a matching connection existed
    bool disconnect(SignalConnectionId id);

    /// removes all connections where `entity` is either the emitter or the listener
    void disconnectAllForEntity(shared::EntityId entity);

    /// removes all registered connections and invokes their cleanup hooks
    void clear();

    /// invokes all callbacks currently connected to `(emitter, signal)`
    void emitSignal(shared::EntityId emitter, std::string_view signal, std::span<const SignalArg> args = {});

    /// returns the number of active connections
    [[nodiscard]] std::size_t connectionCount() const;

    /// sets the diagnostic callback invoked on signal dispatch errors
    void setErrorCallback(ErrorCallback callback);

private:
    struct ConnectionEntry {
        SignalConnectionId id = kInvalidSignalConnectionId;
        shared::EntityId emitter = shared::kInvalidEntityId;
        shared::EntityId listener = shared::kInvalidEntityId;
        std::string signal;
        Callback callback;
        CleanupCallback cleanup;
        bool active = true;
    };

    struct SignalKey {
        shared::EntityId emitter = shared::kInvalidEntityId;
        std::string signal;

        bool operator==(const SignalKey &other) const = default;
    };

    struct SignalKeyHash {
        std::size_t operator()(const SignalKey &key) const noexcept;
    };

    void removeConnectionEntry(std::size_t index);

    static constexpr int kMaxEmitDepth = 32;

    SignalConnectionId m_nextId = 1;
    int m_emitDepth = 0;
    std::vector<ConnectionEntry> m_entries;
    std::unordered_map<SignalConnectionId, std::size_t> m_indexById;
    std::unordered_map<SignalKey, std::vector<SignalConnectionId>, SignalKeyHash> m_connectionsByKey;
    ErrorCallback m_errorCallback;
};

} // namespace kaira::runtime
