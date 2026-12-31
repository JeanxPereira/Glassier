#pragma once

#include <cstdlib>
#include <filesystem>

#include <Glassier/Asset/Locations.h>

// The folder of Apple's parity references (GLASSIER_REFERENCES, else %LOCALAPPDATA%/GlassierReferences on Windows); empty when neither is set.
inline std::filesystem::path ReferenceRoot() {
    if (const char* chosen = std::getenv("GLASSIER_REFERENCES"); chosen != nullptr && chosen[0] != 0) return std::filesystem::path(chosen);
#ifdef _WIN32
    if (const char* local = std::getenv("LOCALAPPDATA"); local != nullptr && local[0] != 0) return std::filesystem::path(local) / "GlassierReferences";
#endif
    return {};
}

// A parity reference under the reference root; empty when it is not there.
inline std::filesystem::path AppleResource(const std::filesystem::path& relative) {
    const std::filesystem::path references = ReferenceRoot();
    std::error_code ignored;
    if (relative.empty() || references.empty() || !std::filesystem::exists(references / relative, ignored)) return {};
    return references / relative;
}

// The assets root (GLASSIER_ASSETS, else the nearest Assets above the current directory); empty when there is none.
inline std::filesystem::path AssetRoot() {
    if (const char* chosen = std::getenv("GLASSIER_ASSETS"); chosen != nullptr && chosen[0] != 0) return std::filesystem::path(chosen);
    for (std::filesystem::path dir = std::filesystem::current_path();; dir = dir.parent_path()) {
        std::error_code ignored;
        if (std::filesystem::is_directory(dir / "Assets", ignored)) return dir / "Assets";
        if (!dir.has_parent_path() || dir.parent_path() == dir) return {};
    }
}

// A run-time file under the assets root (a path of Glassier/Asset/Locations.h over an empty root); empty when it is not there.
inline std::filesystem::path AssetFile(const std::filesystem::path& relative) {
    const std::filesystem::path root = AssetRoot();
    std::error_code ignored;
    if (root.empty() || !std::filesystem::exists(root / relative, ignored)) return {};
    return root / relative;
}

// The assets root when it holds the system's symbol catalog (Symbol::LoadSymbol reads from it); empty otherwise.
inline std::filesystem::path SymbolRoot() {
    return AssetFile(Glassier::Asset::CoreGlyphsBundle({}) / "Contents/Resources/Assets.car").empty() ? std::filesystem::path() : AssetRoot();
}
