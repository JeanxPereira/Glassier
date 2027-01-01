#pragma once

#include <Glassier/Components/TextField.h>
#include <Glassier/Window/OverlayHost.h>
#include <Glassier/Types.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The start of a program over Glassier.
namespace Glassier::App {

// The executable, and the folder it is in.
std::filesystem::path ExecutableFile();
std::filesystem::path ExecutableFolder();
// Where programs keep what a person chose; empty when the system names no such folder. It may not exist yet.
std::filesystem::path DataFolder();
// The assets root (Apple's files at their macOS paths, Glassier/Asset/Locations.h): GLASSIER_ASSETS when it is set, else an
// Assets folder looked for above the executable and then above the working directory, in the repository the program was built from and in
// DataFolder(); empty when there is none.
std::filesystem::path FindAssets(std::filesystem::path start);
std::filesystem::path FindAssets();
// The same with everything `program` must have of macOS in it, as <program>.shard beside the executable tells, or the recipe of the executable's own name: what the folder the programs share,
// DataFolder()/Assets, does not have yet is downloaded from Apple once the person agrees. Empty when they do not, and when it fails (*error
// set). An assets root of any other place is taken as it is. To call before there is a window.
std::filesystem::path ReadyAssets(std::string_view program, std::filesystem::path found, std::string* error);
// What the system font does not have, the other scripts and the emoji, from the fonts of them that `assets` has; those it does not have are
// left as they are. RunWindow does it; to call before the first text of a program without a window. A program that must have them brings them
// with Asset::ScriptFonts and Asset::EmojiFont.
void UseSystemText(const std::filesystem::path& assets);
// The font file the desktop writes its own programs in, for what is shown before Apple's is there; empty when it names none.
std::filesystem::path DesktopFont();
// The theme the system asks programs for.
Appearance SystemAppearance();
// Whether the system asks programs for less motion (macOS's Reduce Motion; on Windows, animation effects turned off).
bool SystemReduceMotion();
// Whether the system asks programs for more contrast (macOS's Increase contrast; on Windows, a contrast theme).
bool SystemIncreasedContrast();
// The system's clipboard for a window's text fields (HostingEnvironment::clipboard); the same object every time.
std::shared_ptr<const Components::Clipboard> SystemClipboard();
// The program's own icon at its largest; null for a program without one. On Linux its desktop entry's, a PNG of the icon theme every other falls back to.
std::shared_ptr<const Image> OwnIcon();
// A failure shown to the person: on stderr, and in a message box for a program without a console.
void ReportFailure(std::string_view program, std::string_view what);
// A line for who makes the program: on stderr, on Windows also to the debugger and, for a program without a console, to the one it was started from.
void Log(std::string_view line);

// "alt+space", "ctrl+shift+k": modifiers and one letter, digit or space; nothing when it is not one.
std::optional<Platform::Shortcut> ParseShortcut(std::string_view text);

// `--name` and `--name value` of a command line.
class Arguments {
public:
    Arguments(int argc, char** argv) : words_(argv + (argc > 0 ? 1 : 0), argv + argc) {}
    bool Has(std::string_view name) const;
    std::optional<std::string> Value(std::string_view name) const;
    // --dark or --light, else the system's.
    Appearance Theme() const;
    // --language pt-BR: the process in that language in place of the person's (Platform::SetProcessLanguages); nothing without it.
    // --right-to-left: the program written from right to left whatever its language (Asset::ForceRightToLeft).
    void UseLanguage() const;
    // --inspect: the inspector over each window (Control-Shift-I) and the warnings of its layout on stderr. GLASSIER_INSPECT set to anything: the
    // warnings, and the inspector when its keys ask for it.
    void UseInspector() const;
    // --reduce-motion, else the system's.
    bool ReduceMotion() const;

private:
    std::vector<std::string> words_;
};

} // namespace Glassier::App
