// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace kaira::runtime
{

struct AudioClipResource;

/// manages the runtime audio backend lifecycle, dynamic buses, sound effects, and streaming music (pure C++20, no Qt/KF)
class AudioEngine
{
public:
    AudioEngine();
    ~AudioEngine();

    AudioEngine(const AudioEngine &) = delete;
    AudioEngine &operator=(const AudioEngine &) = delete;

    /// initializes the audio device and mixing engine; returns false on failure
    bool init();
    /// shuts down the audio backend and releases device resources
    void shutdown();

    /// returns true if `init()` succeeded and `shutdown()` has not run
    [[nodiscard]] bool isInitialized() const
    {
        return m_initialized;
    }

    /// creates a named bus sending to `sendBus` (defaults to "Master"); returns false if name exists or is invalid
    bool addBus(std::string_view name, std::string_view sendBus = "Master");
    /// removes a non-Master bus and reroutes its children to "Master"; returns false if missing or "Master"
    bool removeBus(std::string_view name);
    /// returns true if a bus with `name` exists
    [[nodiscard]] bool hasBus(std::string_view name) const;
    /// returns the names of all registered buses in creation order
    [[nodiscard]] std::vector<std::string> busNames() const;

    /// sets which parent bus `name` routes into; rejects unknown targets, "Master", and cycles
    bool setBusSend(std::string_view name, std::string_view sendBus);
    /// returns the parent bus name for `name`, or empty if `name` is "Master" or unknown
    [[nodiscard]] std::string busSend(std::string_view name) const;

    /// sets the volume of `name` in decibels (values <= -80 dB are treated as silence)
    void setBusVolumeDb(std::string_view name, float db);
    /// returns the stored volume of `name` in decibels (0.0 dB if unknown)
    [[nodiscard]] float busVolumeDb(std::string_view name) const;

    /// sets the mute state of `name` while preserving its stored volume
    void setBusMuted(std::string_view name, bool muted);
    /// returns true if `name` is explicitly muted
    [[nodiscard]] bool isBusMuted(std::string_view name) const;

    /// sets the solo state of `name` (when any bus is soloed, non-soloed non-Master buses are silenced)
    void setBusSolo(std::string_view name, bool solo);
    /// returns true if `name` is soloed
    [[nodiscard]] bool isBusSolo(std::string_view name) const;

    /// plays a one-shot sound effect on `bus` (falls back to "Master" if missing); returns false on failure
    bool playSound(const std::string &path, std::string_view bus = "Master");
    /// plays a one-shot sound effect from encoded audio bytes on `bus`; returns false on failure
    bool playSoundFromMemory(const uint8_t *data, size_t size, std::string_view bus = "Master", std::string_view sourceName = {});
    /// plays a one-shot sound effect from a loaded `AudioClipResource` on `bus`; returns false on failure
    bool playSoundClip(const AudioClipResource &clip, std::string_view bus = "Master");

    /// plays an audio source with volume, pitch, and looping settings on `bus`; returns false on failure
    bool playSource(const std::string &path, float volume = 1.0f, float pitch = 1.0f, bool loop = false, std::string_view bus = "Master");
    /// plays an audio source from encoded audio bytes with volume, pitch, and looping settings on `bus`; returns false on failure
    bool playSourceFromMemory(const uint8_t *data,
                              size_t size,
                              float volume = 1.0f,
                              float pitch = 1.0f,
                              bool loop = false,
                              std::string_view bus = "Master",
                              std::string_view sourceName = {});
    /// plays an audio source from a loaded `AudioClipResource` with volume, pitch, and looping settings on `bus`; returns false on failure
    bool playSourceClip(const AudioClipResource &clip, float volume = 1.0f, float pitch = 1.0f, bool loop = false, std::string_view bus = "Master");
    /// stops and unloads all active audio sources started via `playSource()`
    void stopAllSources();

    /// streams music on `bus` (falls back to "Master" if missing), replacing any active track; returns false on failure
    bool playMusic(const std::string &path, bool loop = true, std::string_view bus = "Master");
    /// streams music from owned encoded audio bytes on `bus`, replacing any active track; returns false on failure
    bool playMusicFromMemory(std::vector<uint8_t> data, bool loop = true, std::string_view bus = "Master", std::string_view sourceName = {});
    /// streams music from a loaded `AudioClipResource` on `bus`, replacing any active track; returns false on failure
    bool playMusicClip(const AudioClipResource &clip, bool loop = true, std::string_view bus = "Master");
    /// stops and unloads the active music track
    void stopMusic();
    /// pauses the active music track without unloading it
    void pauseMusic();
    /// resumes the active music track if one is loaded
    void resumeMusic();
    /// returns true if a music track is currently loaded and playing
    [[nodiscard]] bool isMusicPlaying() const;

    /// converts decibels to linear gain (values <= -80 dB return 0.0)
    [[nodiscard]] static float dbToLinear(float db);
    /// converts linear gain to decibels (values <= 0.0 return -80.0)
    [[nodiscard]] static float linearToDb(float linear);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    bool m_initialized = false;
};

} // namespace kaira::runtime
