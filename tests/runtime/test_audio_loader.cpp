// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include <kaira/runtime/audio_engine.hpp>
#include <kaira/runtime/resource_manager.hpp>
#include <kaira/runtime/zip_asset_source.hpp>

#include <miniz.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace
{

int g_failures = 0;

void check(bool condition, const char *message, int line)
{
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << message << '\n';
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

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

void appendU16(std::vector<uint8_t> &out, uint16_t value)
{
    out.push_back(static_cast<uint8_t>(value & 0xFFu));
    out.push_back(static_cast<uint8_t>((value >> 8u) & 0xFFu));
}

void appendU32(std::vector<uint8_t> &out, uint32_t value)
{
    out.push_back(static_cast<uint8_t>(value & 0xFFu));
    out.push_back(static_cast<uint8_t>((value >> 8u) & 0xFFu));
    out.push_back(static_cast<uint8_t>((value >> 16u) & 0xFFu));
    out.push_back(static_cast<uint8_t>((value >> 24u) & 0xFFu));
}

void appendTag(std::vector<uint8_t> &out, const char *tag)
{
    out.insert(out.end(), tag, tag + 4);
}

// builds a valid 16-bit PCM WAV file in memory so tests need no external fixture files
std::vector<uint8_t> makePcmWav(uint32_t sampleRate, uint16_t channels, uint32_t frameCount)
{
    const uint16_t bitsPerSample = 16;
    const uint16_t blockAlign = static_cast<uint16_t>(channels * (bitsPerSample / 8));
    const uint32_t byteRate = sampleRate * blockAlign;
    const uint32_t dataSize = frameCount * blockAlign;

    std::vector<uint8_t> bytes;
    bytes.reserve(44 + dataSize);
    appendTag(bytes, "RIFF");
    appendU32(bytes, 36 + dataSize);
    appendTag(bytes, "WAVE");
    appendTag(bytes, "fmt ");
    appendU32(bytes, 16); // PCM chunk size
    appendU16(bytes, 1); // PCM format
    appendU16(bytes, channels);
    appendU32(bytes, sampleRate);
    appendU32(bytes, byteRate);
    appendU16(bytes, blockAlign);
    appendU16(bytes, bitsPerSample);
    appendTag(bytes, "data");
    appendU32(bytes, dataSize);

    for (uint32_t i = 0; i < frameCount * channels; ++i) {
        appendU16(bytes, 0);
    }
    return bytes;
}

void writeBytes(const std::filesystem::path &path, const std::vector<uint8_t> &bytes)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

void testInvalidAndCorruptPaths()
{
    ScopedTempDir tmp("kaira_test_audio_invalid");
    kaira::runtime::ResourceManager manager;
    std::string error;

    CHECK(!manager.loadAudioClip("", &error).isValid());
    CHECK(!error.empty());

    error.clear();
    CHECK(!manager.loadAudioClip((tmp.path / "missing.wav").string(), &error).isValid());
    CHECK(!error.empty());

    error.clear();
    CHECK(!manager.loadAudioClip(tmp.path.string(), &error).isValid());
    CHECK(!error.empty());

    const std::filesystem::path corruptPath = tmp.path / "corrupt.wav";
    const std::vector<uint8_t> garbage = {'n', 'o', 't', ' ', 'a', 'u', 'd', 'i', 'o'};
    writeBytes(corruptPath, garbage);
    error.clear();
    const auto corruptHandle = manager.loadAudioClip(corruptPath.string(), &error);
    CHECK(!corruptHandle.isValid());
    CHECK(!error.empty());
    CHECK(!manager.hasAudioClip(corruptHandle));

    const std::filesystem::path truncatedPath = tmp.path / "truncated.wav";
    std::vector<uint8_t> truncated = makePcmWav(22050, 1, 2205);
    truncated.resize(20);
    writeBytes(truncatedPath, truncated);
    error.clear();
    CHECK(!manager.loadAudioClip(truncatedPath.string(), &error).isValid());
    CHECK(!error.empty());
}

void testDirectoryAudioClipLoading()
{
    ScopedTempDir tmp("kaira_test_audio_dir");
    const std::vector<uint8_t> wav = makePcmWav(22050, 2, 4410);
    const std::filesystem::path wavPath = tmp.path / "sfx/jump.wav";
    writeBytes(wavPath, wav);

    kaira::runtime::ResourceManager manager;
    manager.setProjectRoot(tmp.path);

    std::string error;
    const auto handle = manager.loadAudioClip("sfx/jump.wav", &error);
    CHECK(handle.isValid());
    CHECK(error.empty());
    CHECK(manager.hasAudioClip(handle));

    const auto *clip = manager.getAudioClip(handle);
    CHECK(clip != nullptr);
    if (clip != nullptr) {
        CHECK(clip->sampleRate == 22050u);
        CHECK(clip->channels == 2u);
        CHECK(clip->frameCount == 4410u);
        CHECK(std::fabs(clip->durationSeconds - 0.2) < 1e-6);
        CHECK(clip->data == wav);
    }

    const auto cachedHandle = manager.loadAudioClip("sfx/jump.wav", &error);
    CHECK(cachedHandle == handle);

    CHECK(manager.unloadAudioClip(handle));
    CHECK(!manager.hasAudioClip(handle));
    CHECK(manager.getAudioClip(handle) == nullptr);
}

void testZipAudioClipLoading()
{
    ScopedTempDir tmp("kaira_test_audio_zip");
    const std::filesystem::path zipPath = tmp.path / "pack.zip";
    const std::vector<uint8_t> wav = makePcmWav(44100, 1, 4410);
    const std::vector<uint8_t> corrupt = {'b', 'a', 'd', 'w', 'a', 'v'};

    mz_zip_archive archive{};
    CHECK(mz_zip_writer_init_file(&archive, zipPath.string().c_str(), 0) == MZ_TRUE);
    CHECK(mz_zip_writer_add_mem(&archive, "audio/hit.wav", wav.data(), wav.size(), MZ_DEFAULT_COMPRESSION) == MZ_TRUE);
    CHECK(mz_zip_writer_add_mem(&archive, "audio/corrupt.wav", corrupt.data(), corrupt.size(), MZ_DEFAULT_COMPRESSION) == MZ_TRUE);
    CHECK(mz_zip_writer_finalize_archive(&archive) == MZ_TRUE);
    CHECK(mz_zip_writer_end(&archive) == MZ_TRUE);

    std::string error;
    auto source = std::make_shared<kaira::runtime::ZipAssetSource>();
    CHECK(source->open(zipPath, &error));
    CHECK(error.empty());

    kaira::runtime::ResourceManager manager;
    manager.setAssetSource(source);
    CHECK(manager.isPacked());

    const auto handle = manager.loadAudioClip("audio/hit.wav", &error);
    CHECK(handle.isValid());
    CHECK(error.empty());

    const auto *clip = manager.getAudioClip(handle);
    CHECK(clip != nullptr);
    if (clip != nullptr) {
        CHECK(clip->path == "audio/hit.wav");
        CHECK(clip->sampleRate == 44100u);
        CHECK(clip->channels == 1u);
        CHECK(clip->frameCount == 4410u);
        CHECK(std::fabs(clip->durationSeconds - 0.1) < 1e-6);
        CHECK(clip->data == wav);
    }

    error.clear();
    CHECK(!manager.loadAudioClip("audio/corrupt.wav", &error).isValid());
    CHECK(!error.empty());

    error.clear();
    CHECK(!manager.loadAudioClip("audio/missing.wav", &error).isValid());
    CHECK(!error.empty());
}

void testUninitializedAudioEngineMemoryCalls()
{
    const std::vector<uint8_t> wav = makePcmWav(22050, 1, 2205);
    kaira::runtime::AudioClipResource clip;
    clip.path = "test.wav";
    clip.data = wav;

    kaira::runtime::AudioEngine engine;
    CHECK(!engine.isInitialized());
    CHECK(!engine.playSoundFromMemory(wav.data(), wav.size(), "Master", "test.wav"));
    CHECK(!engine.playSoundClip(clip));
    CHECK(!engine.playSourceFromMemory(wav.data(), wav.size(), 1.0f, 1.0f, false, "Master", "test.wav"));
    CHECK(!engine.playSourceClip(clip));
    CHECK(!engine.playMusicFromMemory(wav, true, "Master", "test.wav"));
    CHECK(!engine.playMusicClip(clip));
}

} // namespace

int main()
{
    testInvalidAndCorruptPaths();
    testDirectoryAudioClipLoading();
    testZipAudioClipLoading();
    testUninitializedAudioEngineMemoryCalls();
    return g_failures == 0 ? 0 : 1;
}
