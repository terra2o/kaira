// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/audio_engine.hpp"

#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

namespace kaira::runtime
{

namespace
{

constexpr std::string_view kMasterBusName = "Master";
constexpr float kSilenceDb = -80.0f;

} // namespace

struct AudioBusState {
    std::string name;
    std::string sendBus;
    float volumeDb = 0.0f;
    bool muted = false;
    bool solo = false;
    std::unique_ptr<ma_sound_group> group;
    bool groupInitialized = false;
};

struct AudioEngine::Impl {
    ma_engine engine{};
    ma_sound music{};
    bool musicLoaded = false;
    std::vector<std::unique_ptr<ma_sound>> activeSources;
    std::vector<AudioBusState> buses;

    Impl()
    {
        ensureMasterBus();
    }

    void ensureMasterBus()
    {
        if (findBusIndex(kMasterBusName) >= 0) {
            return;
        }
        AudioBusState master;
        master.name = std::string(kMasterBusName);
        buses.push_back(std::move(master));
    }

    [[nodiscard]] int findBusIndex(std::string_view name) const
    {
        for (size_t i = 0; i < buses.size(); ++i) {
            if (buses[i].name == name) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    [[nodiscard]] bool createsCycle(std::string_view busName, std::string_view targetSend) const
    {
        std::string_view current = targetSend;
        while (!current.empty()) {
            if (current == busName) {
                return true;
            }
            const int idx = findBusIndex(current);
            if (idx < 0) {
                return false;
            }
            current = buses[static_cast<size_t>(idx)].sendBus;
        }
        return false;
    }

    [[nodiscard]] bool anyBusSoloed() const
    {
        return std::any_of(buses.begin(), buses.end(), [](const AudioBusState &bus) {
            return bus.solo;
        });
    }

    [[nodiscard]] ma_sound_group *groupForBus(std::string_view busName)
    {
        const int idx = findBusIndex(busName);
        if (idx < 0) {
            return nullptr;
        }
        AudioBusState &bus = buses[static_cast<size_t>(idx)];
        if (bus.name == kMasterBusName || !bus.groupInitialized) {
            return nullptr;
        }
        return bus.group.get();
    }

    void initBusGroup(AudioBusState &bus, bool engineInitialized)
    {
        if (!engineInitialized || bus.name == kMasterBusName || bus.groupInitialized) {
            return;
        }
        if (!bus.group) {
            bus.group = std::make_unique<ma_sound_group>();
        }
        ma_sound_group *parent = groupForBus(bus.sendBus);
        const ma_result result = ma_sound_group_init(&engine, 0, parent, bus.group.get());
        if (result != MA_SUCCESS) {
            std::fprintf(stderr, "kaira: failed to init audio bus '%s' (miniaudio error %d)\n", bus.name.c_str(), static_cast<int>(result));
            return;
        }
        bus.groupInitialized = true;
    }

    void uninitBusGroup(AudioBusState &bus)
    {
        if (!bus.groupInitialized || !bus.group) {
            return;
        }
        ma_sound_group_uninit(bus.group.get());
        bus.groupInitialized = false;
    }

    void applyAllGains(bool engineInitialized)
    {
        if (!engineInitialized) {
            return;
        }
        const bool soloActive = anyBusSoloed();
        for (AudioBusState &bus : buses) {
            const bool isMaster = (bus.name == kMasterBusName);
            const bool silencedBySolo = soloActive && !isMaster && !bus.solo;
            const float gain = (bus.muted || silencedBySolo) ? 0.0f : AudioEngine::dbToLinear(bus.volumeDb);
            if (isMaster) {
                ma_engine_set_volume(&engine, gain);
            } else if (bus.groupInitialized && bus.group) {
                ma_sound_group_set_volume(bus.group.get(), gain);
            }
        }
    }

    void uninitMusic()
    {
        if (!musicLoaded) {
            return;
        }
        ma_sound_uninit(&music);
        musicLoaded = false;
    }

    void uninitSources()
    {
        for (auto &source : activeSources) {
            ma_sound_uninit(source.get());
        }
        activeSources.clear();
    }
};

AudioEngine::AudioEngine()
    : m_impl(std::make_unique<Impl>())
{
}

AudioEngine::~AudioEngine()
{
    shutdown();
}

bool AudioEngine::init()
{
    if (m_initialized) {
        return true;
    }

    const ma_result result = ma_engine_init(nullptr, &m_impl->engine);
    if (result != MA_SUCCESS) {
        std::fprintf(stderr, "kaira: failed to initialize audio engine (miniaudio error %d)\n", static_cast<int>(result));
        return false;
    }

    m_initialized = true;
    for (AudioBusState &bus : m_impl->buses) {
        m_impl->initBusGroup(bus, m_initialized);
    }
    m_impl->applyAllGains(m_initialized);
    return true;
}

void AudioEngine::shutdown()
{
    if (!m_initialized || !m_impl) {
        return;
    }

    m_impl->uninitSources();
    m_impl->uninitMusic();
    for (auto it = m_impl->buses.rbegin(); it != m_impl->buses.rend(); ++it) {
        m_impl->uninitBusGroup(*it);
    }
    ma_engine_uninit(&m_impl->engine);
    m_initialized = false;
}

bool AudioEngine::addBus(std::string_view name, std::string_view sendBus)
{
    if (name.empty() || m_impl->findBusIndex(name) >= 0) {
        return false;
    }
    if (m_impl->findBusIndex(sendBus) < 0) {
        return false;
    }

    AudioBusState bus;
    bus.name = std::string(name);
    bus.sendBus = std::string(sendBus);
    m_impl->buses.push_back(std::move(bus));
    m_impl->initBusGroup(m_impl->buses.back(), m_initialized);
    m_impl->applyAllGains(m_initialized);
    return true;
}

bool AudioEngine::removeBus(std::string_view name)
{
    if (name == kMasterBusName) {
        return false;
    }
    const int idx = m_impl->findBusIndex(name);
    if (idx < 0) {
        return false;
    }

    for (AudioBusState &bus : m_impl->buses) {
        if (bus.sendBus == name) {
            bus.sendBus = std::string(kMasterBusName);
            if (m_initialized && bus.groupInitialized && bus.group) {
                ma_node_attach_output_bus(bus.group.get(), 0, ma_engine_get_endpoint(&m_impl->engine), 0);
            }
        }
    }

    m_impl->uninitBusGroup(m_impl->buses[static_cast<size_t>(idx)]);
    m_impl->buses.erase(m_impl->buses.begin() + idx);
    m_impl->applyAllGains(m_initialized);
    return true;
}

bool AudioEngine::hasBus(std::string_view name) const
{
    return m_impl->findBusIndex(name) >= 0;
}

std::vector<std::string> AudioEngine::busNames() const
{
    std::vector<std::string> names;
    names.reserve(m_impl->buses.size());
    for (const AudioBusState &bus : m_impl->buses) {
        names.push_back(bus.name);
    }
    return names;
}

bool AudioEngine::setBusSend(std::string_view name, std::string_view sendBus)
{
    if (name == kMasterBusName) {
        return false;
    }
    const int idx = m_impl->findBusIndex(name);
    const int targetIdx = m_impl->findBusIndex(sendBus);
    if (idx < 0 || targetIdx < 0 || m_impl->createsCycle(name, sendBus)) {
        return false;
    }

    AudioBusState &bus = m_impl->buses[static_cast<size_t>(idx)];
    bus.sendBus = std::string(sendBus);
    if (m_initialized && bus.groupInitialized && bus.group) {
        ma_sound_group *parent = m_impl->groupForBus(sendBus);
        ma_node *targetNode = parent ? static_cast<ma_node *>(parent) : ma_engine_get_endpoint(&m_impl->engine);
        ma_node_attach_output_bus(bus.group.get(), 0, targetNode, 0);
    }
    return true;
}

std::string AudioEngine::busSend(std::string_view name) const
{
    const int idx = m_impl->findBusIndex(name);
    if (idx < 0) {
        return {};
    }
    return m_impl->buses[static_cast<size_t>(idx)].sendBus;
}

void AudioEngine::setBusVolumeDb(std::string_view name, float db)
{
    const int idx = m_impl->findBusIndex(name);
    if (idx < 0) {
        return;
    }
    m_impl->buses[static_cast<size_t>(idx)].volumeDb = db;
    m_impl->applyAllGains(m_initialized);
}

float AudioEngine::busVolumeDb(std::string_view name) const
{
    const int idx = m_impl->findBusIndex(name);
    if (idx < 0) {
        return 0.0f;
    }
    return m_impl->buses[static_cast<size_t>(idx)].volumeDb;
}

void AudioEngine::setBusMuted(std::string_view name, bool muted)
{
    const int idx = m_impl->findBusIndex(name);
    if (idx < 0) {
        return;
    }
    m_impl->buses[static_cast<size_t>(idx)].muted = muted;
    m_impl->applyAllGains(m_initialized);
}

bool AudioEngine::isBusMuted(std::string_view name) const
{
    const int idx = m_impl->findBusIndex(name);
    if (idx < 0) {
        return false;
    }
    return m_impl->buses[static_cast<size_t>(idx)].muted;
}

void AudioEngine::setBusSolo(std::string_view name, bool solo)
{
    const int idx = m_impl->findBusIndex(name);
    if (idx < 0) {
        return;
    }
    m_impl->buses[static_cast<size_t>(idx)].solo = solo;
    m_impl->applyAllGains(m_initialized);
}

bool AudioEngine::isBusSolo(std::string_view name) const
{
    const int idx = m_impl->findBusIndex(name);
    if (idx < 0) {
        return false;
    }
    return m_impl->buses[static_cast<size_t>(idx)].solo;
}

bool AudioEngine::playSound(const std::string &path, std::string_view bus)
{
    if (!m_initialized || path.empty()) {
        return false;
    }

    ma_sound_group *group = m_impl->groupForBus(bus);
    const ma_result result = ma_engine_play_sound(&m_impl->engine, path.c_str(), group);
    if (result != MA_SUCCESS) {
        std::fprintf(stderr, "kaira: failed to play sound '%s' (miniaudio error %d)\n", path.c_str(), static_cast<int>(result));
        return false;
    }

    return true;
}

bool AudioEngine::playSource(const std::string &path, float volume, float pitch, bool loop, std::string_view bus)
{
    if (!m_initialized || path.empty()) {
        return false;
    }

    auto sound = std::make_unique<ma_sound>();
    ma_sound_group *group = m_impl->groupForBus(bus);
    const ma_result result = ma_sound_init_from_file(&m_impl->engine, path.c_str(), 0, group, nullptr, sound.get());
    if (result != MA_SUCCESS) {
        std::fprintf(stderr, "kaira: failed to load audio source '%s' (miniaudio error %d)\n", path.c_str(), static_cast<int>(result));
        return false;
    }

    ma_sound_set_volume(sound.get(), volume);
    ma_sound_set_pitch(sound.get(), pitch);
    ma_sound_set_looping(sound.get(), loop ? MA_TRUE : MA_FALSE);
    ma_sound_start(sound.get());
    m_impl->activeSources.push_back(std::move(sound));
    return true;
}

bool AudioEngine::playMusic(const std::string &path, bool loop, std::string_view bus)
{
    if (!m_initialized || path.empty()) {
        return false;
    }

    m_impl->uninitMusic();

    ma_sound_group *group = m_impl->groupForBus(bus);
    const ma_result result = ma_sound_init_from_file(&m_impl->engine, path.c_str(), MA_SOUND_FLAG_STREAM, group, nullptr, &m_impl->music);
    if (result != MA_SUCCESS) {
        std::fprintf(stderr, "kaira: failed to load music '%s' (miniaudio error %d)\n", path.c_str(), static_cast<int>(result));
        return false;
    }

    m_impl->musicLoaded = true;
    ma_sound_set_looping(&m_impl->music, loop ? MA_TRUE : MA_FALSE);
    ma_sound_start(&m_impl->music);
    return true;
}

void AudioEngine::stopAllSources()
{
    if (!m_initialized) {
        return;
    }
    m_impl->uninitSources();
}

void AudioEngine::stopMusic()
{
    if (!m_initialized || !m_impl) {
        return;
    }

    m_impl->uninitMusic();
}

void AudioEngine::pauseMusic()
{
    if (!m_initialized || !m_impl->musicLoaded) {
        return;
    }

    ma_sound_stop(&m_impl->music);
}

void AudioEngine::resumeMusic()
{
    if (!m_initialized || !m_impl->musicLoaded) {
        return;
    }

    ma_sound_start(&m_impl->music);
}

bool AudioEngine::isMusicPlaying() const
{
    if (!m_initialized || !m_impl->musicLoaded) {
        return false;
    }

    return ma_sound_is_playing(&m_impl->music) == MA_TRUE;
}

float AudioEngine::dbToLinear(float db)
{
    if (db <= kSilenceDb) {
        return 0.0f;
    }
    return std::pow(10.0f, db / 20.0f);
}

float AudioEngine::linearToDb(float linear)
{
    if (linear <= 0.0f) {
        return kSilenceDb;
    }
    const float db = 20.0f * std::log10(linear);
    return (db <= kSilenceDb) ? kSilenceDb : db;
}

} // namespace kaira::runtime
