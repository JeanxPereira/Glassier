#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include <volk.h>

namespace Glassier::Platform {

// The Vulkan pipeline cache kept between runs, so a launch after a rebuild does not compile every glass pipeline again (the
// driver's own cache is keyed to the executable and was cold after each rebuild). The file holds a small envelope of its own
// (a magic, a version, the data's length and a 64-bit FNV-1a hash of it) around the bytes vkGetPipelineCacheData gave; it is
// taken only whole, with its hash right, and when the Vulkan header inside it (VkPipelineCacheHeaderVersionOne) names this
// device's vendor, device and pipelineCacheUUID: a driver update changes the UUID and the file is then left unread.

// The identity a pipeline cache's data must carry to be given to this device (VkPhysicalDeviceProperties).
struct PipelineCacheIdentity {
    std::uint32_t vendorId = 0;
    std::uint32_t deviceId = 0;
    std::uint8_t uuid[VK_UUID_SIZE] = {};
};

// Whether Vulkan pipeline cache data begins with a version-one header (its length at least 32 and within the data) for `identity`.
bool PipelineCacheDataFits(std::span<const std::uint8_t> data, const PipelineCacheIdentity& identity);

// The cache data a file holds when its envelope is whole and the data fits `identity`; empty otherwise (no file, a short or
// damaged file, another device or driver).
std::vector<std::uint8_t> ReadPipelineCache(const std::filesystem::path& file, const PipelineCacheIdentity& identity);

// The data written in its envelope to a temporary file beside `file`, then renamed over `file`: a reader finds the old file or
// the new one, never part of one. The folder is made when it is missing. False and *error when a step fails (the temporary file
// is then removed).
bool WritePipelineCache(const std::filesystem::path& file, std::span<const std::uint8_t> data, std::string* error);

// The per-user cache file: the path in the environment variable GLASSIER_PIPELINE_CACHE when it is set, otherwise
// %LOCALAPPDATA%\Glassier\PipelineCache.bin; empty when neither is known (the cache is then not kept).
std::filesystem::path PipelineCachePath();

} // namespace Glassier::Platform
