#include <Glassier/Render/PipelineCache.h>

#include <cstdlib>

namespace Glassier::Platform {

//@own: GLASSIER_PIPELINE_CACHE, or %LOCALAPPDATA%\Glassier\PipelineCache.bin
std::filesystem::path PipelineCachePath() {
    if (const wchar_t* chosen = _wgetenv(L"GLASSIER_PIPELINE_CACHE"); chosen != nullptr && chosen[0] != 0) return std::filesystem::path(chosen);
    const wchar_t* local = _wgetenv(L"LOCALAPPDATA");
    if (local == nullptr || *local == L'\0') return {};
    return std::filesystem::path(local) / L"Glassier" / L"PipelineCache.bin";
}

} // namespace Glassier::Platform
