// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/audio_engine.hpp"
#include "audio_loader.hpp"
#include "kaira/runtime/resource_manager.hpp"

#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <system_error>
#include <utility>
#include <vector>

namespace kaira::runtime
{

namespace
{

constexpr std::string_view kMasterBusName = "Master";
constexpr float kSilenceDb = -80.0f;

void setError(std::string *outError, const std::string &message)
{
    if (outError != nullptr) {
        *outError = message;
    }
}

bool readRegularAudioFile(const std::string &path, std::vector<uint8_t> &outBytes, std::string *outError)
{
    std::error_code ec;
    const std::filesystem::path fsPath(path);
    if (!std::filesystem::is_regular_file(fsPath, ec) || ec) {
        setError(outError, "audio file does not exist or is not a regular file: " + path);
        return false;
    }

    std::ifstream file(fsPath, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        setError(outError, "failed to open audio file: " + path);
        return false;
    }

    const std::streamsize fileSize = file.tellg();
    if (fileSize <= 0) {
        setError(outError, "audio file is empty or unreadable: " + path);
        return false;
    }

    std::vector<uint8_t> bytes(static_cast<size_t>(fileSize));
    file.seekg(0, std::ios::beg);
    if (!file.read(reinterpret_cast<char *>(bytes.data()), fileSize)) {
        setError(outError, "failed to read audio file: " + path);
        return false;
    }

    outBytes = std::move(bytes);
    return true;
}

} // namespace

struct ActiveSound {
    ma_sound sound{};
    ma_decoder decoder{};
    std::vector<uint8_t> data;
    bool hasDecoder = false;
    bool initialized = false;

    void uninit()
    {
        // sound must be uninitialized before its backing decoder and buffer
        if (initialized) {
            ma_sound_uninit(&sound);
            initialized = false;
        }
        if (hasDecoder) {
            ma_decoder_uninit(&decoder);
            hasDecoder = false;
        }
        data.clear();
    }

    ~ActiveSound()
    {
        uninit();
    }

    ActiveSound() = default;
    ActiveSound(const ActiveSound &) = delete;
    ActiveSound &operator=(const ActiveSound &) = delete;
};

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
    ma_decoder musicDecoder{};
    std::vector<uint8_t> musicData;
    bool musicHasDecoder = false;
    bool musicLoaded = false;
    std::vector<std::unique_ptr<ActiveSound>> activeSources;
    std::vector<std::unique_ptr<ActiveSound>> oneShotSounds;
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
        if (musicLoaded) {
            ma_sound_uninit(&music);
            musicLoaded = false;
        }
        if (musicHasDecoder) {
            ma_decoder_uninit(&musicDecoder);
            musicHasDecoder = false;
        }
        musicData.clear();
    }

    void pruneFinishedOneShots()
    {
        oneShotSounds.erase(std::remove_if(oneShotSounds.begin(),
                                           oneShotSounds.end(),
                                           [](const std::unique_ptr<ActiveSound> &entry) {
                                               return !entry || !entry->initialized || ma_sound_at_end(&entry->sound) == MA_TRUE;
                                           }),
                            oneShotSounds.end());
    }

    void uninitOneShots()
    {
        for (auto &entry : oneShotSounds) {
            if (entry) {
                entry->uninit();
            }
        }
        oneShotSounds.clear();
    }

    void uninitSources()
    {
        for (auto &source : activeSources) {
            if (source) {
                source->uninit();
            }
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

    m_impl->uninitOneShots();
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

bool AudioEngine::playSoundFromMemory(const uint8_t *data, size_t size, std::string_view bus, std::string_view sourceName)
{
    if (!m_initialized || data == nullptr || size == 0) {
        return false;
    }

    m_impl->pruneFinishedOneShots();

    auto entry = std::make_unique<ActiveSound>();
    entry->data.assign(data, data + size);
    const ma_result decoderResult = ma_decoder_init_memory(entry->data.data(), entry->data.size(), nullptr, &entry->decoder);
    if (decoderResult != MA_SUCCESS) {
        std::fprintf(stderr,
                     "kaira: failed to decode sound '%.*s' from memory (miniaudio error %d)\n",
                     static_cast<int>(sourceName.size()),
                     sourceName.data(),
                     static_cast<int>(decoderResult));
        return false;
    }
    entry->hasDecoder = true;

    ma_sound_group *group = m_impl->groupForBus(bus);
    const ma_result soundResult = ma_sound_init_from_data_source(&m_impl->engine, &entry->decoder, 0, group, &entry->sound);
    if (soundResult != MA_SUCCESS) {
        std::fprintf(stderr,
                     "kaira: failed to play sound '%.*s' from memory (miniaudio error %d)\n",
                     static_cast<int>(sourceName.size()),
                     sourceName.data(),
                     static_cast<int>(soundResult));
        return false;
    }

    entry->initialized = true;
    ma_sound_start(&entry->sound);
    m_impl->oneShotSounds.push_back(std::move(entry));
    return true;
}

bool AudioEngine::playSoundClip(const AudioClipResource &clip, std::string_view bus)
{
    return playSoundFromMemory(clip.data.data(), clip.data.size(), bus, clip.path);
}

bool AudioEngine::playSource(const std::string &path, float volume, float pitch, bool loop, std::string_view bus)
{
    if (!m_initialized || path.empty()) {
        return false;
    }

    auto entry = std::make_unique<ActiveSound>();
    ma_sound_group *group = m_impl->groupForBus(bus);
    const ma_result result = ma_sound_init_from_file(&m_impl->engine, path.c_str(), 0, group, nullptr, &entry->sound);
    if (result != MA_SUCCESS) {
        std::fprintf(stderr, "kaira: failed to load audio source '%s' (miniaudio error %d)\n", path.c_str(), static_cast<int>(result));
        return false;
    }

    entry->initialized = true;
    ma_sound_set_volume(&entry->sound, volume);
    ma_sound_set_pitch(&entry->sound, pitch);
    ma_sound_set_looping(&entry->sound, loop ? MA_TRUE : MA_FALSE);
    ma_sound_start(&entry->sound);
    m_impl->activeSources.push_back(std::move(entry));
    return true;
}

bool AudioEngine::playSourceFromMemory(const uint8_t *data,
                                       size_t size,
                                       float volume,
                                       float pitch,
                                       bool loop,
                                       std::string_view bus,
                                       std::string_view sourceName)
{
    if (!m_initialized || data == nullptr || size == 0) {
        return false;
    }

    auto entry = std::make_unique<ActiveSound>();
    entry->data.assign(data, data + size);
    const ma_result decoderResult = ma_decoder_init_memory(entry->data.data(), entry->data.size(), nullptr, &entry->decoder);
    if (decoderResult != MA_SUCCESS) {
        std::fprintf(stderr,
                     "kaira: failed to decode audio source '%.*s' from memory (miniaudio error %d)\n",
                     static_cast<int>(sourceName.size()),
                     sourceName.data(),
                     static_cast<int>(decoderResult));
        return false;
    }
    entry->hasDecoder = true;

    ma_sound_group *group = m_impl->groupForBus(bus);
    const ma_result soundResult = ma_sound_init_from_data_source(&m_impl->engine, &entry->decoder, 0, group, &entry->sound);
    if (soundResult != MA_SUCCESS) {
        std::fprintf(stderr,
                     "kaira: failed to load audio source '%.*s' from memory (miniaudio error %d)\n",
                     static_cast<int>(sourceName.size()),
                     sourceName.data(),
                     static_cast<int>(soundResult));
        return false;
    }

    entry->initialized = true;
    ma_sound_set_volume(&entry->sound, volume);
    ma_sound_set_pitch(&entry->sound, pitch);
    ma_sound_set_looping(&entry->sound, loop ? MA_TRUE : MA_FALSE);
    ma_sound_start(&entry->sound);
    m_impl->activeSources.push_back(std::move(entry));
    return true;
}

bool AudioEngine::playSourceClip(const AudioClipResource &clip, float volume, float pitch, bool loop, std::string_view bus)
{
    return playSourceFromMemory(clip.data.data(), clip.data.size(), volume, pitch, loop, bus, clip.path);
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

bool AudioEngine::playMusicFromMemory(std::vector<uint8_t> data, bool loop, std::string_view bus, std::string_view sourceName)
{
    if (!m_initialized || data.empty()) {
        return false;
    }

    m_impl->uninitMusic();

    m_impl->musicData = std::move(data);
    const ma_result decoderResult = ma_decoder_init_memory(m_impl->musicData.data(), m_impl->musicData.size(), nullptr, &m_impl->musicDecoder);
    if (decoderResult != MA_SUCCESS) {
        std::fprintf(stderr,
                     "kaira: failed to decode music '%.*s' from memory (miniaudio error %d)\n",
                     static_cast<int>(sourceName.size()),
                     sourceName.data(),
                     static_cast<int>(decoderResult));
        m_impl->musicData.clear();
        return false;
    }
    m_impl->musicHasDecoder = true;

    ma_sound_group *group = m_impl->groupForBus(bus);
    const ma_result soundResult = ma_sound_init_from_data_source(&m_impl->engine, &m_impl->musicDecoder, MA_SOUND_FLAG_STREAM, group, &m_impl->music);
    if (soundResult != MA_SUCCESS) {
        std::fprintf(stderr,
                     "kaira: failed to stream music '%.*s' from memory (miniaudio error %d)\n",
                     static_cast<int>(sourceName.size()),
                     sourceName.data(),
                     static_cast<int>(soundResult));
        m_impl->uninitMusic();
        return false;
    }

    m_impl->musicLoaded = true;
    ma_sound_set_looping(&m_impl->music, loop ? MA_TRUE : MA_FALSE);
    ma_sound_start(&m_impl->music);
    return true;
}

bool AudioEngine::playMusicClip(const AudioClipResource &clip, bool loop, std::string_view bus)
{
    if (clip.data.empty()) {
        return false;
    }
    std::vector<uint8_t> copy = clip.data;
    return playMusicFromMemory(std::move(copy), loop, bus, clip.path);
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

bool loadAudioClipFromMemory(std::vector<uint8_t> data, const std::string &sourceName, AudioClipResource &outResource, std::string *outError)
{
    if (data.empty()) {
        setError(outError, "audio data is empty: " + sourceName);
        return false;
    }

    ma_decoder decoder{};
    const ma_result result = ma_decoder_init_memory(data.data(), data.size(), nullptr, &decoder);
    if (result != MA_SUCCESS) {
        setError(outError, "miniaudio failed to decode audio '" + sourceName + "' (error " + std::to_string(static_cast<int>(result)) + ")");
        return false;
    }

    ma_format format = ma_format_unknown;
    ma_uint32 channels = 0;
    ma_uint32 sampleRate = 0;
    const ma_result formatResult = ma_decoder_get_data_format(&decoder, &format, &channels, &sampleRate, nullptr, 0);

    ma_uint64 frameCount = 0;
    const ma_result lengthResult = ma_decoder_get_length_in_pcm_frames(&decoder, &frameCount);
    ma_decoder_uninit(&decoder);

    if (formatResult != MA_SUCCESS || sampleRate == 0 || channels == 0) {
        setError(outError, "audio clip has invalid format metadata: " + sourceName);
        return false;
    }

    AudioClipResource loaded;
    loaded.path = sourceName;
    loaded.sampleRate = static_cast<uint32_t>(sampleRate);
    loaded.channels = static_cast<uint32_t>(channels);
    if (lengthResult == MA_SUCCESS) {
        loaded.frameCount = static_cast<uint64_t>(frameCount);
        loaded.durationSeconds = static_cast<double>(frameCount) / static_cast<double>(sampleRate);
    }
    loaded.data = std::move(data);

    outResource = std::move(loaded);
    return true;
}

bool loadAudioClipFromFile(const std::string &path, AudioClipResource &outResource, std::string *outError)
{
    std::vector<uint8_t> bytes;
    if (!readRegularAudioFile(path, bytes, outError)) {
        return false;
    }

    return loadAudioClipFromMemory(std::move(bytes), path, outResource, outError);
}

} // namespace kaira::runtime
