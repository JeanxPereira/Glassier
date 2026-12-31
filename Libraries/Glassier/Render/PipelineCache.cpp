#include <Glassier/Render/PipelineCache.h>
#include <Glassier/Render/GpuDevice.h>

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <random>
#include <system_error>

namespace Glassier::Platform {

namespace {

constexpr char kMagic[4] = {'G', 'L', 'P', 'C'};
constexpr std::uint32_t kVersion = 2; // 1 hashed its data byte by byte
constexpr std::size_t kEnvelope = 24; // magic, version, the data's length (8 bytes) and its hash (8 bytes)
constexpr std::size_t kVulkanHeader = 16 + VK_UUID_SIZE; // VkPipelineCacheHeaderVersionOne

//@own: 64-bit FNV-1a of the cache data in words of 8 bytes, its last bytes alone: the envelope's check that the file is whole
std::uint64_t Hash(std::span<const std::uint8_t> data) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    const std::size_t words = data.size() / sizeof(std::uint64_t);
    for (std::size_t i = 0; i < words; ++i) {
        std::uint64_t word = 0;
        std::memcpy(&word, data.data() + i * sizeof word, sizeof word);
        h ^= word;
        h *= 0x100000001b3ull;
    }
    for (const std::uint8_t byte : data.subspan(words * sizeof(std::uint64_t))) {
        h ^= byte;
        h *= 0x100000001b3ull;
    }
    return h;
}

//@own: a little-endian 32-bit value at `at`
std::uint32_t Read32(const std::uint8_t* at) {
    std::uint32_t value = 0;
    std::memcpy(&value, at, sizeof value);
    return value;
}

//@own: a little-endian 64-bit value at `at`
std::uint64_t Read64(const std::uint8_t* at) {
    std::uint64_t value = 0;
    std::memcpy(&value, at, sizeof value);
    return value;
}

//@own: error text for a failed step of a write
bool Fail(std::string* error, const std::string& what) {
    if (error != nullptr) *error = what;
    return false;
}

} // namespace

//@own: whether Vulkan pipeline cache data's version-one header names this device and driver
bool PipelineCacheDataFits(std::span<const std::uint8_t> data, const PipelineCacheIdentity& identity) {
    if (data.size() < kVulkanHeader) return false;
    const std::uint32_t length = Read32(data.data());
    const std::uint32_t version = Read32(data.data() + 4);
    if (length < kVulkanHeader || length > data.size() || version != VK_PIPELINE_CACHE_HEADER_VERSION_ONE) return false;
    return Read32(data.data() + 8) == identity.vendorId && Read32(data.data() + 12) == identity.deviceId &&
           std::memcmp(data.data() + 16, identity.uuid, VK_UUID_SIZE) == 0;
}

//@own: the cache data of a whole file that fits the device, empty otherwise
std::vector<std::uint8_t> ReadPipelineCache(const std::filesystem::path& file, const PipelineCacheIdentity& identity) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    std::error_code code;
    const std::uintmax_t size = std::filesystem::file_size(file, code);
    if (code) return {};
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (!in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) return {};
    if (bytes.size() < kEnvelope || std::memcmp(bytes.data(), kMagic, sizeof kMagic) != 0 || Read32(bytes.data() + 4) != kVersion) return {};
    const std::uint64_t length = Read64(bytes.data() + 8);
    if (length != bytes.size() - kEnvelope) return {};
    const std::span<const std::uint8_t> data(bytes.data() + kEnvelope, bytes.size() - kEnvelope);
    if (Read64(bytes.data() + 16) != Hash(data) || !PipelineCacheDataFits(data, identity)) return {};
    bytes.erase(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(kEnvelope));
    return bytes;
}

//@own: the data in its envelope written to a temporary file, then renamed over the cache file
bool WritePipelineCache(const std::filesystem::path& file, std::span<const std::uint8_t> data, std::string* error) {
    static const unsigned process = std::random_device{}();   // apart from another process's temporary file
    static std::atomic<unsigned> serial{0};
    std::error_code code;
    if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), code);
    if (code) return Fail(error, "create_directories " + file.parent_path().string() + ": " + code.message());
    std::filesystem::path temporary = file;
    temporary += ".tmp-" + std::to_string(process) + "-" + std::to_string(serial.fetch_add(1));
    std::uint8_t envelope[kEnvelope] = {};
    std::memcpy(envelope, kMagic, sizeof kMagic);
    std::memcpy(envelope + 4, &kVersion, sizeof kVersion);
    const std::uint64_t length = data.size(), hash = Hash(data);
    std::memcpy(envelope + 8, &length, sizeof length);
    std::memcpy(envelope + 16, &hash, sizeof hash);
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(envelope), static_cast<std::streamsize>(kEnvelope));
        out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        out.close();
        if (!out) {
            std::filesystem::remove(temporary, code);
            return Fail(error, "writing " + temporary.string() + " failed");
        }
    }
    std::filesystem::rename(temporary, file, code);
    if (code) {
        const std::string why = code.message();
        std::filesystem::remove(temporary, code);
        return Fail(error, "renaming over " + file.string() + " failed: " + why);
    }
    return true;
}

} // namespace Glassier::Platform
