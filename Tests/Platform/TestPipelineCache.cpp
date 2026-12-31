// The Vulkan pipeline cache kept between runs (PipelineCache.h): a file is taken only whole and for the device and driver it was
// made on, it is replaced in one rename, and a GPU device loads it at creation and writes it back.
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/PipelineCache.h>

#include <doctest/doctest.h>

#include <windows.h>

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>
#include "../Unverified.h"

using namespace Glassier::Platform;
namespace fs = std::filesystem;

namespace {

// A folder of its own under the temporary folder, emptied before and after.
struct Folder {
    fs::path path;
    explicit Folder(const char* name) : path(fs::temp_directory_path() / name) {
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~Folder() {
        std::error_code code;
        fs::remove_all(path, code);
    }
};

PipelineCacheIdentity Identity(std::uint8_t seed) {
    PipelineCacheIdentity identity;
    identity.vendorId = 0x10DE;
    identity.deviceId = 0x2504;
    for (std::uint8_t i = 0; i < VK_UUID_SIZE; ++i) identity.uuid[i] = static_cast<std::uint8_t>(seed + i);
    return identity;
}

// Cache data with a version-one header for `identity` and `extra` bytes after it.
std::vector<std::uint8_t> Data(const PipelineCacheIdentity& identity, std::size_t extra) {
    std::vector<std::uint8_t> data(16 + VK_UUID_SIZE + extra);
    const std::uint32_t header[4] = {16 + VK_UUID_SIZE, VK_PIPELINE_CACHE_HEADER_VERSION_ONE, identity.vendorId, identity.deviceId};
    std::memcpy(data.data(), header, sizeof header);
    std::memcpy(data.data() + 16, identity.uuid, VK_UUID_SIZE);
    for (std::size_t i = 0; i < extra; ++i) data[16 + VK_UUID_SIZE + i] = static_cast<std::uint8_t>(i * 7 + 3);
    return data;
}

std::vector<std::uint8_t> Bytes(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void Store(const fs::path& file, const std::vector<std::uint8_t>& bytes) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

} // namespace

TEST_CASE("Pipeline cache data fits only the device and driver its header names") {
    const PipelineCacheIdentity identity = Identity(1);
    const std::vector<std::uint8_t> data = Data(identity, 100);
    CHECK(PipelineCacheDataFits(data, identity));
    CHECK_FALSE(PipelineCacheDataFits(data, Identity(2)));  // another driver: another pipelineCacheUUID
    PipelineCacheIdentity otherDevice = identity;
    otherDevice.deviceId += 1;
    CHECK_FALSE(PipelineCacheDataFits(data, otherDevice));
    PipelineCacheIdentity otherVendor = identity;
    otherVendor.vendorId = 0x1002;
    CHECK_FALSE(PipelineCacheDataFits(data, otherVendor));
    CHECK_FALSE(PipelineCacheDataFits(std::span<const std::uint8_t>(data.data(), 31), identity));
    std::vector<std::uint8_t> badVersion = data;
    badVersion[4] = 2;
    CHECK_FALSE(PipelineCacheDataFits(badVersion, identity));
    std::vector<std::uint8_t> longHeader = data;
    longHeader[0] = 200; // a header longer than the data
    CHECK_FALSE(PipelineCacheDataFits(longHeader, identity));
}

TEST_CASE("A pipeline cache file is read back whole, and refused when damaged, cut short or for another device") {
    Folder folder("GlassierTestPipelineCache");
    const fs::path file = folder.path / "Nested" / "PipelineCache.bin"; // the folder is made by the write
    const PipelineCacheIdentity identity = Identity(5);
    const std::vector<std::uint8_t> data = Data(identity, 4000);
    std::string error;
    REQUIRE(WritePipelineCache(file, data, &error));
    CHECK(ReadPipelineCache(file, identity) == data);
    CHECK(ReadPipelineCache(file, Identity(6)).empty());
    CHECK(ReadPipelineCache(folder.path / "Absent.bin", identity).empty());

    const std::vector<std::uint8_t> whole = Bytes(file);
    std::vector<std::uint8_t> damaged = whole;
    damaged[whole.size() - 10] ^= 0x40;
    Store(file, damaged);
    CHECK(ReadPipelineCache(file, identity).empty());
    Store(file, std::vector<std::uint8_t>(whole.begin(), whole.end() - 1));
    CHECK(ReadPipelineCache(file, identity).empty());
    Store(file, {});
    CHECK(ReadPipelineCache(file, identity).empty());
}

TEST_CASE("A pipeline cache write replaces the file in one rename and leaves no temporary file") {
    Folder folder("GlassierTestPipelineCacheReplace");
    const fs::path file = folder.path / "PipelineCache.bin";
    const PipelineCacheIdentity identity = Identity(9);
    std::string error;
    REQUIRE(WritePipelineCache(file, Data(identity, 10), &error));
    const std::vector<std::uint8_t> second = Data(identity, 20);
    REQUIRE(WritePipelineCache(file, second, &error));
    CHECK(ReadPipelineCache(file, identity) == second);
    int entries = 0;
    for (const fs::directory_entry& entry : fs::directory_iterator(folder.path)) {
        ++entries;
        CHECK(entry.path().filename() == "PipelineCache.bin");
    }
    CHECK(entries == 1);
}

TEST_CASE("The pipeline cache file is the one GLASSIER_PIPELINE_CACHE names, else under LOCALAPPDATA") {
    _wputenv_s(L"GLASSIER_PIPELINE_CACHE", L"C:\\Somewhere\\Cache.bin");
    CHECK(PipelineCachePath() == fs::path(L"C:\\Somewhere\\Cache.bin"));
    _wputenv_s(L"GLASSIER_PIPELINE_CACHE", L"");
    const wchar_t* local = _wgetenv(L"LOCALAPPDATA");
    if (local != nullptr) CHECK(PipelineCachePath() == fs::path(local) / L"Glassier" / L"PipelineCache.bin");
}

TEST_CASE("A GPU device loads the pipeline cache file at creation and writes it back") {
    Folder folder("GlassierTestPipelineCacheDevice");
    const fs::path file = folder.path / "PipelineCache.bin";
    _wputenv_s(L"GLASSIER_PIPELINE_CACHE", file.c_str());
    std::string error;
    {
        auto device = GpuDevice::Create(nullptr, &error);
        if (!device) {
            _wputenv_s(L"GLASSIER_PIPELINE_CACHE", L"");
            Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
            return;
        }
        CHECK(device->PipelineCache() != VK_NULL_HANDLE);
        CHECK(device->PipelineCacheLoadedBytes() == 0); // no file yet
        REQUIRE(device->SavePipelineCache(&error));
        CHECK(!ReadPipelineCache(file, device->CacheIdentity()).empty());
    }
    // A file for another driver is left unread; the device starts with an empty cache and writes its own over it at the end.
    std::vector<std::uint8_t> foreign = Data(Identity(77), 64);
    REQUIRE(WritePipelineCache(file, foreign, &error));
    {
        auto device = GpuDevice::Create(nullptr, &error);
        REQUIRE(device);
        CHECK(device->PipelineCacheLoadedBytes() == 0);
    }
    {
        auto device = GpuDevice::Create(nullptr, &error);
        REQUIRE(device);
        CHECK(device->PipelineCacheLoadedBytes() > 0); // the file the last device wrote as it was destroyed
    }
    _wputenv_s(L"GLASSIER_PIPELINE_CACHE", L"");
}
