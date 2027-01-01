#pragma once

#include <GlassierApp/App.h>
#include <GlassierApp/Window.h>

#include <Glassier/Window/Metrics.h>

#include <filesystem>
#include <string>

// A window's content drawn with no window, for the checks: over a photograph, with a script of events, its last frame written as a PNG.
namespace Glassier::App {

// --dump <png> [--scale s] [--do script] [--settle s] [--language pt-BR] [--timing] [--framed]: `content` in a body of `body` points in the arguments' theme.
//   The script's steps are apart by semicolons: "wait s", "move x y", "press x y" (down and up), "double x y", "menu x y" (the
//   right button), "drop x y file" (over the window and let go), "down x y", "up x y", "wheel x y lines across",
//   "text words", "key Name" (Down, Up, Left, Right, Escape, Return, Tab, Space, Backspace, a letter,
//   Comma; "Control+C" with Control held), "hold Control Shift Option" (of them those held from there on, none to let go). Frames are drawn a sixtieth apart meanwhile, and
//   for --settle (a second and a half unless given) after the last. --timing prints each frame longer than a sixtieth, how long they all took,
//   and what the content's layers cost over 120 more at the end.
//   --photo <file> is the picture behind the content, instead of the rainbow.
//   --framed gives the content the window it would be in, with nothing behind it: its traffic lights where `toolbar` puts them, its corners, rim and
//   shadow, as macOS pictures a window alone.
// 0 when the picture was written, else 1 with the reason reported.
int DumpContent(const Arguments& arguments, const std::filesystem::path& resources, WindowContent content, Size body, std::string_view program, const Window::TitlebarToolbar& toolbar = {});

} // namespace Glassier::App
