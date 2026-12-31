// ExtractApple: fills an assets root (Assets at the repository root by default) with the files of Apple's the kit and its tests read, copied from a
// macOS root to the same paths. What Glassier does not read in place yet is converted under Extracted/: the photograph the glass's preview embeds in
// its binary. Nothing it writes is ever committed.

#include "AppleFiles.h"
#include "PreviewPhoto.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

namespace {

//@own: the files and folders copied as they are, relative to the macOS root and to the assets root alike
constexpr const char* Copied[] = {
    "System/Library/Fonts/SFNS.ttf",
    "System/Library/Fonts/SFNSItalic.ttf",
    "System/Library/Fonts/SFNSMono.ttf",
    "System/Library/Fonts/SFNSMonoItalic.ttf",
    "System/Library/Fonts/SFNSRounded.ttf",
    "System/Library/Fonts/NewYork.ttf",
    "System/Library/Fonts/NewYorkItalic.ttf",
    "System/Library/PrivateFrameworks/SFSymbols.framework/Versions/A/Resources/CoreGlyphs.bundle",
    "System/Library/PrivateFrameworks/SFSymbols.framework/Versions/A/Resources/CoreGlyphsPrivate.bundle",
    "System/Library/PrivateFrameworks/DesignLibrary.framework/Versions/A/Resources/Assets.car",
    "System/Library/Frameworks/AppKit.framework/Versions/C/Resources/Assets.car",
    "System/Library/Frameworks/AppKit.framework/Versions/C/Resources/Menus.loctable",
    "System/Library/Frameworks/AppKit.framework/Versions/C/Resources/Info.plist",
    "System/Library/Frameworks/AppKit.framework/Versions/C/Resources/MenuCommands.loctable",
    "System/Library/Frameworks/AppKit.framework/Versions/C/Resources/ApplePopover.clr",
    "System/Library/Frameworks/AppKit.framework/Versions/C/Resources/ApplePopoverTopBar.clr",
    "System/Library/Frameworks/AppKit.framework/Versions/C/Resources/NSColorPopover.loctable",
    "System/Library/Frameworks/SwiftUI.framework/Versions/A/Resources/Info.plist",
    "System/Library/Frameworks/SwiftUI.framework/Versions/A/Resources/MainMenu.loctable",
    "System/Library/CoreServices/SystemAppearance.bundle/Contents/Resources/Assets.car",
    "System/Library/CoreServices/SystemAppearance.bundle/Contents/Resources/Aqua.car",
    "System/Library/CoreServices/SystemAppearance.bundle/Contents/Resources/DarkAqua.car",
    "System/Library/Colors",
    "System/Library/PrivateFrameworks/AppearancePreferencesFramework.framework/Versions/A/Resources",
    "System/Library/CoreServices/NotificationCenter.app/Contents/Info.plist",
    "System/Library/CoreServices/NotificationCenter.app/Contents/Resources",
};

//@own: resources folders only some files of are copied, whose language folders are too: they are what says which languages a bundle has
constexpr const char* Languages[] = {
    "System/Library/Frameworks/AppKit.framework/Versions/C/Resources",
    "System/Library/Frameworks/SwiftUI.framework/Versions/A/Resources",
};

//@own: the photograph AppearancePreferencesFramework embeds (Notes Settings\LiquidGlassPreview.md), found in its cache file, decoded and written as <out>/Extracted/AppearancePreferencesFramework/EmbeddedPhoto.png; 0 on success, 2 when it cannot
int ExtractPreviewPhoto(const std::string& cacheFile, const std::string& out) {
    std::error_code error;
    if (!fs::is_regular_file(cacheFile, error)) {
        std::printf("NOT VERIFIED: the cache file is missing: %s\n", cacheFile.c_str());
        return 2;
    }
    std::ifstream stream(cacheFile, std::ios::binary);
    const std::vector<std::uint8_t> file((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    std::string literal;
    if (!PreviewPhoto::FindLiteral(file, PreviewPhoto::kLiteralPrefix, PreviewPhoto::kLiteralLength, &literal)) {
        std::printf("NOT VERIFIED: the embedded photograph's literal is not in %s\n", cacheFile.c_str());
        return 2;
    }
    std::vector<std::uint8_t> heif;
    std::string reason;
    if (!PreviewPhoto::DecodeLiteral(literal, &heif, &reason) || !PreviewPhoto::LooksLikeHeif(heif)) {
        std::printf("NOT VERIFIED: the embedded photograph does not decode to a HEIF file: %s\n", reason.c_str());
        return 2;
    }
    const fs::path directory = fs::path(out) / "Extracted" / "AppearancePreferencesFramework";
    fs::create_directories(directory, error);
    const fs::path target = directory / "EmbeddedPhoto.png";
    if (!PreviewPhoto::WriteHeifAsPng(heif, target.string(), &reason)) {
        std::printf("NOT VERIFIED: the embedded photograph cannot be written: %s\n", reason.c_str());
        return 2;
    }
    std::printf("ExtractApple: EmbeddedPhoto.png written to %s\n", target.generic_string().c_str());
    return 0;
}

}  // namespace

//@own: command line entry of the tool
int main(int argc, char** argv) {
    std::string out = "Assets", root, cacheFile;
    bool understood = true;
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument = argv[i];
        std::string* const target = argument == "--root" ? &root : argument == "--cache-file" ? &cacheFile : argument == "--out" ? &out : nullptr;
        if (target == nullptr || i + 1 >= argc) understood = false;
        else *target = argv[++i];
    }
    if (!understood || root.empty()) {
        std::printf("ExtractApple --root <macOS root> [--cache-file <file>] [--out <folder>]\n"
                    "  --root        a macOS root: its files at their paths, from System/\n"
                    "  --cache-file  the file of the shared cache that holds AppearancePreferencesFramework's strings, for the preview's photograph\n"
                    "  --out         the assets root, Assets when it is not given\n");
        return 2;
    }
    const int copied = std::max(AppleFiles::Copy(Copied, root, out), AppleFiles::CopyLanguages(Languages, root, out));
    if (cacheFile.empty()) return std::printf("ExtractApple: no --cache-file, so the preview's photograph was not extracted\n"), copied;
    return std::max(copied, ExtractPreviewPhoto(cacheFile, out));
}
