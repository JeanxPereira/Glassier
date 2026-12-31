#pragma once

#include <Glassier/Literal.h>

#include <filesystem>
#include <string>

// Where Apple's files are under an assets root. The root holds them at the paths macOS gives them, relative to "/",
// copied and never converted; what is still converted ahead of use waits under Extracted/ until Glassier reads its
// source in place.
//
// Each path written here is also kept in a section of the programs that use it, one after the other with zeros between: Tools/Shard reads there
// what a program must have of macOS. A path that ends in "/" is everything in the folder, and one that ends in "*.lproj" the names of the
// languages' folders.
namespace Glassier::Asset {

#if defined(_WIN32)
#define GLASSIER_KEPT_FILE [[gnu::section(".glfile")]]
#else
#define GLASSIER_KEPT_FILE [[gnu::section("glfile")]]
#endif

template <Literal kPath>
struct UsedFile {
    GLASSIER_KEPT_FILE static inline constexpr Literal kText = kPath;
};

#undef GLASSIER_KEPT_FILE

// The path itself. The compiler is told nothing of what is done with it, so it stays in the program, and goes with the code that asks for it.
template <Literal kPath>
const char* File() {
    const char* text = UsedFile<kPath>::kText.text;
    __asm__ volatile("" : "+r"(text));
    return text;
}
// Says that the code that calls it reads these, by paths it makes itself.
template <Literal... kPaths>
void Uses() { (static_cast<void>(File<kPaths>()), ...); }

// The system font.
inline std::filesystem::path SystemFont(const std::filesystem::path& root) { return root / File<"System/Library/Fonts/SFNS.ttf">(); }
// Its italic.
inline std::filesystem::path ItalicSystemFont(const std::filesystem::path& root) { return root / File<"System/Library/Fonts/SFNSItalic.ttf">(); }
// The system font of the monospaced design.
inline std::filesystem::path MonospacedSystemFont(const std::filesystem::path& root) { return root / File<"System/Library/Fonts/SFNSMono.ttf">(); }
inline std::filesystem::path MonospacedItalicSystemFont(const std::filesystem::path& root) { return root / File<"System/Library/Fonts/SFNSMonoItalic.ttf">(); }
// The rounded design, which has no italic.
inline std::filesystem::path RoundedSystemFont(const std::filesystem::path& root) { return root / File<"System/Library/Fonts/SFNSRounded.ttf">(); }
// The serif design, New York.
inline std::filesystem::path SerifSystemFont(const std::filesystem::path& root) { return root / File<"System/Library/Fonts/NewYork.ttf">(); }
inline std::filesystem::path SerifItalicSystemFont(const std::filesystem::path& root) { return root / File<"System/Library/Fonts/NewYorkItalic.ttf">(); }

// The emoji font, for the programs whose text is a person's own (Text::UseEmoji): 192 MB, so it is not every program's.
inline std::filesystem::path EmojiFont(const std::filesystem::path& root) { return root / File<"System/Library/Fonts/Apple Color Emoji.ttc">(); }

// A private framework of /System/Library/PrivateFrameworks, and its resources.
inline std::filesystem::path PrivateFramework(const std::filesystem::path& root, const char* framework) {
    return root / "System/Library/PrivateFrameworks" / (std::string(framework) + ".framework");
}
inline std::filesystem::path PrivateFrameworkResources(const std::filesystem::path& root, const char* framework) {
    return PrivateFramework(root, framework) / "Versions/A/Resources";
}

// The symbol catalogs' bundles, inside SFSymbols.framework.
inline std::filesystem::path CoreGlyphsBundle(const std::filesystem::path& root) {
    Uses<"System/Library/PrivateFrameworks/SFSymbols.framework/Versions/A/Resources/CoreGlyphs.bundle/Contents/Resources/Assets.car">();
    return PrivateFrameworkResources(root, "SFSymbols") / "CoreGlyphs.bundle";
}
inline std::filesystem::path CoreGlyphsPrivateBundle(const std::filesystem::path& root) {
    Uses<"System/Library/PrivateFrameworks/SFSymbols.framework/Versions/A/Resources/CoreGlyphsPrivate.bundle/Contents/Resources/Assets.car">();
    return PrivateFrameworkResources(root, "SFSymbols") / "CoreGlyphsPrivate.bundle";
}

// DesignLibrary's catalog: the window's controls and symbols of its own.
inline std::filesystem::path DesignLibraryCatalog(const std::filesystem::path& root) {
    return root / File<"System/Library/PrivateFrameworks/DesignLibrary.framework/Versions/A/Resources/Assets.car">();
}
// Appearance settings' framework: the preview of the glass, its photographs and its words.
inline std::filesystem::path AppearancePreferences(const std::filesystem::path& root) {
    Uses<"System/Library/PrivateFrameworks/AppearancePreferencesFramework.framework/Versions/A/Resources/">();
    return PrivateFramework(root, "AppearancePreferencesFramework");
}

// The system's colour lists (Apple.clr, System.clr, Crayons.clr), what NSColorList finds in the system domain's Colors.
inline std::filesystem::path SystemColorLists(const std::filesystem::path& root) {
    Uses<"System/Library/Colors/">();
    return root / "System/Library/Colors";
}
// AppKit's asset catalog (the colour panel's Spectrum, pencils and pointer).
inline std::filesystem::path AppKitCatalog(const std::filesystem::path& root) { return root / File<"System/Library/Frameworks/AppKit.framework/Versions/C/Resources/Assets.car">(); }
// AppKit itself, whose string tables hold the Apple menu.
inline std::filesystem::path AppKitFramework(const std::filesystem::path& root) {
    Uses<"System/Library/Frameworks/AppKit.framework/Versions/C/Resources/Info.plist", "System/Library/Frameworks/AppKit.framework/Versions/C/Resources/*.lproj", "System/Library/Frameworks/AppKit.framework/Versions/C/Resources/Menus.loctable",
         "System/Library/Frameworks/AppKit.framework/Versions/C/Resources/MenuCommands.loctable">();
    return root / "System/Library/Frameworks/AppKit.framework";
}
// SwiftUI, whose MainMenu table holds a program's standard menus.
inline std::filesystem::path SwiftUIFramework(const std::filesystem::path& root) {
    Uses<"System/Library/Frameworks/SwiftUI.framework/Versions/A/Resources/Info.plist", "System/Library/Frameworks/SwiftUI.framework/Versions/A/Resources/*.lproj", "System/Library/Frameworks/SwiftUI.framework/Versions/A/Resources/MainMenu.loctable">();
    return root / "System/Library/Frameworks/SwiftUI.framework";
}
// SystemAppearance's asset catalog (the colour pickers' toolbar images).
inline std::filesystem::path SystemAppearanceCatalog(const std::filesystem::path& root) {
    return root / File<"System/Library/CoreServices/SystemAppearance.bundle/Contents/Resources/Assets.car">();
}
// SystemAppearance's appearance catalogs, whose COLORS trees hold the named system colours: Aqua's (light) and DarkAqua's.
inline std::filesystem::path AquaCatalog(const std::filesystem::path& root) {
    return root / File<"System/Library/CoreServices/SystemAppearance.bundle/Contents/Resources/Aqua.car">();
}
inline std::filesystem::path DarkAquaCatalog(const std::filesystem::path& root) {
    return root / File<"System/Library/CoreServices/SystemAppearance.bundle/Contents/Resources/DarkAqua.car">();
}
// macOS's fonts of the scripts the system font does not have, for the programs whose text is a person's own (Text::UseScripts): about 100 MB with
// PingFang, which has the Japanese letters too, so they are not every program's.
inline std::filesystem::path ScriptFonts(const std::filesystem::path& root) {
    Uses<"System/Library/Fonts/AppleSDGothicNeo.ttc", "System/Library/Fonts/SFArabic.ttf", "System/Library/Fonts/SFHebrew.ttf", "System/Library/Fonts/ThonburiUI.ttc", "System/Library/Fonts/SFIndia.ttc",
         "System/Library/PrivateFrameworks/FontServices.framework/Versions/A/Resources/Reserved/PingFangUI.ttc">();
    return root / "System/Library/Fonts";
}

// What is converted ahead of use.
inline std::filesystem::path Extracted(const std::filesystem::path& root) {
    Uses<"Extracted/">();
    return root / "Extracted";
}

}  // namespace Glassier::Asset
