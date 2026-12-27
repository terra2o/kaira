// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/signal_dispatcher.hpp"

#include <algorithm>
#include <functional>

namespace kaira::runtime
{

std::size_t SignalDispatcher::SignalKeyHash::operator()(const SignalKey &key) const noexcept
{
    const std::size_t h1 = std::hash<shared::EntityId>{}(key.emitter);
    const std::size_t h2 = std::hash<std::string>{}(key.signal);
    return h1 ^ (h2 + 0x9e3779b97f4a7c15ULL + (h1 << 6) + (h1 >> 2));
}

SignalDispatcher::~SignalDispatcher()
{
    clear();
}

SignalConnectionId
SignalDispatcher::connect(shared::EntityId emitter, std::string_view signal, Callback callback, shared::EntityId listener, CleanupCallback cleanup)
{
    if (emitter == shared::kInvalidEntityId || signal.empty() || !callback) {
        return kInvalidSignalConnectionId;
    }

    const SignalConnectionId id = m_nextId++;
    ConnectionEntry entry;
    entry.id = id;
    entry.emitter = emitter;
    entry.listener = listener;
    entry.signal = std::string(signal);
    entry.callback = std::move(callback);
    entry.cleanup = std::move(cleanup);
    entry.active = true;

    const std::size_t index = m_entries.size();
    m_entries.push_back(std::move(entry));
    m_indexById.emplace(id, index);
    m_connectionsByKey[SignalKey{emitter, std::string(signal)}].push_back(id);
    return id;
}

void SignalDispatcher::removeConnectionEntry(std::size_t index)
{
    ConnectionEntry &entry = m_entries[index];
    if (!entry.active) {
        return;
    }
    entry.active = false;
    const SignalConnectionId id = entry.id;
    const SignalKey key{entry.emitter, entry.signal};
    CleanupCallback cleanup = std::move(entry.cleanup);
    entry.callback = {};

    m_indexById.erase(id);
    if (auto keyIt = m_connectionsByKey.find(key); keyIt != m_connectionsByKey.end()) {
        auto &vec = keyIt->second;
        vec.erase(std::remove(vec.begin(), vec.end(), id), vec.end());
        if (vec.empty()) {
            m_connectionsByKey.erase(keyIt);
        }
    }

    // swap-with-back when not emitting so memory stays compact
    if (m_emitDepth == 0) {
        const std::size_t lastIndex = m_entries.size() - 1;
        if (index != lastIndex) {
            m_entries[index] = std::move(m_entries[lastIndex]);
            m_indexById[m_entries[index].id] = index;
        }
        m_entries.pop_back();
    }

    if (cleanup) {
        cleanup(id);
    }
}

bool SignalDispatcher::disconnect(SignalConnectionId id)
{
    const auto it = m_indexById.find(id);
    if (it == m_indexById.end()) {
        return false;
    }
    removeConnectionEntry(it->second);
    return true;
}

void SignalDispatcher::disconnectAllForEntity(shared::EntityId entity)
{
    if (entity == shared::kInvalidEntityId) {
        return;
    }

    std::vector<SignalConnectionId> toRemove;
    for (const auto &entry : m_entries) {
        if (entry.active && (entry.emitter == entity || entry.listener == entity)) {
            toRemove.push_back(entry.id);
        }
    }
    for (const SignalConnectionId id : toRemove) {
        disconnect(id);
    }
}

void SignalDispatcher::clear()
{
    std::vector<CleanupCallback> cleanups;
    cleanups.reserve(m_entries.size());
    std::vector<SignalConnectionId> ids;
    ids.reserve(m_entries.size());

    for (auto &entry : m_entries) {
        if (entry.active && entry.cleanup) {
            cleanups.push_back(std::move(entry.cleanup));
            ids.push_back(entry.id);
        }
        entry.active = false;
        entry.callback = {};
    }

    m_entries.clear();
    m_indexById.clear();
    m_connectionsByKey.clear();

    for (std::size_t i = 0; i < cleanups.size(); ++i) {
        cleanups[i](ids[i]);
    }
}

void SignalDispatcher::emitSignal(shared::EntityId emitter, std::string_view signal, std::span<const SignalArg> args)
{
    if (emitter == shared::kInvalidEntityId || signal.empty()) {
        return;
    }

    if (m_emitDepth >= kMaxEmitDepth) {
        if (m_errorCallback) {
            m_errorCallback("signal recursion limit exceeded while emitting '" + std::string(signal) + "'");
        }
        return;
    }

    const SignalKey key{emitter, std::string(signal)};
    const auto keyIt = m_connectionsByKey.find(key);
    if (keyIt == m_connectionsByKey.end()) {
        return;
    }

    // snapshot connection ids so callbacks can safely connect or disconnect mid-emission
    const std::vector<SignalConnectionId> snapshot = keyIt->second;
    ++m_emitDepth;

    for (const SignalConnectionId id : snapshot) {
        const auto idxIt = m_indexById.find(id);
        if (idxIt == m_indexById.end()) {
            continue;
        }
        const ConnectionEntry &entry = m_entries[idxIt->second];
        if (!entry.active || !entry.callback) {
            continue;
        }
        Callback cb = entry.callback;
        cb(args);
    }

    --m_emitDepth;

    // compact entries deactivated during emission once we unwind to top level
    if (m_emitDepth == 0) {
        for (std::size_t i = m_entries.size(); i > 0; --i) {
            const std::size_t idx = i - 1;
            if (!m_entries[idx].active) {
                const std::size_t lastIdx = m_entries.size() - 1;
                if (idx != lastIdx) {
                    m_entries[idx] = std::move(m_entries[lastIdx]);
                    m_indexById[m_entries[idx].id] = idx;
                }
                m_entries.pop_back();
            }
        }
    }
}

std::size_t SignalDispatcher::connectionCount() const
{
    return m_indexById.size();
}

void SignalDispatcher::setErrorCallback(ErrorCallback callback)
{
    m_errorCallback = std::move(callback);
}

} // namespace kaira::runtime
