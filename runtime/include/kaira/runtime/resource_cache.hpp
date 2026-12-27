// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/runtime/resource_handle.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace kaira::runtime
{

/// slot-based resource pool with generational handles and key-based deduplication
template<typename T, typename Tag>
class ResourceCache
{
public:
    using Handle = ResourceHandle<Tag>;

    /// inserts `value` under `key`, returning a new handle (replaces existing entry if `key` is already cached)
    Handle insert(std::string key, T value)
    {
        if (auto it = m_keyToHandle.find(key); it != m_keyToHandle.end()) {
            const Handle existing = it->second;
            if (isAlive(existing)) {
                m_slots[existing.index].value = std::move(value);
                return existing;
            }
            m_keyToHandle.erase(it);
        }

        uint32_t index = 0;
        if (!m_freeIndices.empty()) {
            index = m_freeIndices.back();
            m_freeIndices.pop_back();
        } else {
            index = static_cast<uint32_t>(m_slots.size());
            m_slots.emplace_back();
        }

        Slot &slot = m_slots[index];
        if (slot.generation == 0) {
            slot.generation = 1;
        }
        slot.alive = true;
        slot.key = std::move(key);
        slot.value = std::move(value);

        const Handle handle{index, slot.generation};
        m_keyToHandle.emplace(slot.key, handle);
        ++m_liveCount;
        return handle;
    }

    /// finds a cached handle by key, returning an invalid handle if absent
    [[nodiscard]] Handle find(std::string_view key) const
    {
        auto it = m_keyToHandle.find(std::string(key));
        if (it == m_keyToHandle.end()) {
            return {};
        }
        return isAlive(it->second) ? it->second : Handle{};
    }

    /// returns a pointer to the live resource, or nullptr if the handle is invalid or stale
    [[nodiscard]] T *get(Handle handle) noexcept
    {
        if (!isAlive(handle)) {
            return nullptr;
        }
        return &m_slots[handle.index].value;
    }

    /// returns a const pointer to the live resource, or nullptr if the handle is invalid or stale
    [[nodiscard]] const T *get(Handle handle) const noexcept
    {
        if (!isAlive(handle)) {
            return nullptr;
        }
        return &m_slots[handle.index].value;
    }

    /// returns true when `handle` refers to a currently live resource
    [[nodiscard]] bool isAlive(Handle handle) const noexcept
    {
        if (!handle.isValid() || handle.index >= m_slots.size()) {
            return false;
        }
        const Slot &slot = m_slots[handle.index];
        return slot.alive && slot.generation == handle.generation;
    }

    /// removes the resource identified by `handle`, bumping its slot generation and invoking `destroyFn` if provided
    template<typename DestroyFn>
    bool release(Handle handle, DestroyFn &&destroyFn)
    {
        if (!isAlive(handle)) {
            return false;
        }
        Slot &slot = m_slots[handle.index];
        destroyFn(slot.value);
        m_keyToHandle.erase(slot.key);
        slot.key.clear();
        slot.value = T{};
        slot.alive = false;
        slot.generation = nextGeneration(slot.generation);
        m_freeIndices.push_back(handle.index);
        --m_liveCount;
        return true;
    }

    /// removes the resource identified by `handle` without a custom destroyer
    bool release(Handle handle)
    {
        return release(handle, [](T &) { });
    }

    /// releases every live resource, invoking `destroyFn` on each before clearing
    template<typename DestroyFn>
    void clear(DestroyFn &&destroyFn)
    {
        for (Slot &slot : m_slots) {
            if (!slot.alive) {
                continue;
            }
            destroyFn(slot.value);
            slot.key.clear();
            slot.value = T{};
            slot.alive = false;
            slot.generation = nextGeneration(slot.generation);
        }
        m_keyToHandle.clear();
        m_freeIndices.clear();
        for (uint32_t i = 0; i < static_cast<uint32_t>(m_slots.size()); ++i) {
            m_freeIndices.push_back(i);
        }
        m_liveCount = 0;
    }

    /// releases every live resource without a custom destroyer
    void clear()
    {
        clear([](T &) { });
    }

    /// invokes `fn` on every live cached resource
    template<typename Fn>
    void forEach(Fn &&fn)
    {
        for (Slot &slot : m_slots) {
            if (slot.alive) {
                fn(slot.value);
            }
        }
    }

    /// returns the number of currently live resources in the cache
    [[nodiscard]] size_t size() const noexcept
    {
        return m_liveCount;
    }

private:
    struct Slot {
        uint32_t generation = 0;
        bool alive = false;
        std::string key;
        T value{};
    };

    static uint32_t nextGeneration(uint32_t current) noexcept
    {
        const uint32_t next = current + 1;
        return next == 0 ? 1 : next;
    }

    std::vector<Slot> m_slots;
    std::vector<uint32_t> m_freeIndices;
    std::unordered_map<std::string, Handle> m_keyToHandle;
    size_t m_liveCount = 0;
};

} // namespace kaira::runtime
