#include "Platform/Linux/UserFolders.h"

#include <Glassier/Render/PipelineCache.h>

namespace Glassier::Platform {

//@own: GLASSIER_PIPELINE_CACHE, or $XDG_CACHE_HOME/Glassier/PipelineCache.bin
std::filesystem::path PipelineCachePath() {
    if (const char* chosen = std::getenv("GLASSIER_PIPELINE_CACHE"); chosen != nullptr && chosen[0] != '\0') return std::filesystem::path(chosen);
    const std::filesystem::path cache = UserFolder("XDG_CACHE_HOME", ".cache");
    return cache.empty() ? cache : cache / "Glassier" / "PipelineCache.bin";
}

} // namespace Glassier::Platform
