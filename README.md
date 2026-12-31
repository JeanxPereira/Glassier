<picture>
  <source media="(prefers-color-scheme: dark)" srcset="Docs/Images/HeroDark.webp">
  <img src="Docs/Images/HeroLight.webp" alt="Glassier: a complete UI kit in the style of macOS 27, on a card of Liquid Glass over the Golden Gate, with buttons, a slider of colors, a switch, segments and a search field of glass beside it">
</picture>

<h1 align="center">Glassier</h1>

<p align="center">A UI kit in the style of macOS 27, for Windows and Linux, in C++.</p>

<p align="center"><a href="#a-window">A window</a> · <a href="#components">Components</a> · <a href="#install">Install</a> · <a href="Docs/">Documentation</a></p>

## A window

A view is a struct with a `body()`. Change its `State`, and what depends on it is drawn again.

```cpp
#include <Glassier/UI.h>
#include <GlassierApp/ViewWindow.h>

#include <format>

using namespace Glassier::UI;

struct CounterView {
    State<int> count = 0;

    Element body() {
        return VStack(Center, 16, Text(std::format("Pressed {} times", *count)),
                      ActionButton("Press", [*this] { count += 1; })
                          .ButtonStyle(GlassProminent)
                          .ControlSize(ExtraLarge));
    }
};

int main(int argc, char** argv) {
    return Glassier::App::RunView(argc, argv, {.body = {360, 240}, .program = "Counter"}, CounterView{});
}
```

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="Docs/Images/CounterDark.webp">
    <img src="Docs/Images/CounterLight.webp" width="472" alt="The window of this program: the words Pressed 3 times over a blue button, Press">
  </picture>
</p>

A sidebar, a toolbar and a page under them are a `NavigationSplitView`, and the picture goes on behind the glass by itself.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="Docs/Images/PhotosDark.webp">
  <img src="Docs/Images/PhotosLight.webp" alt="A window of photographs with a sidebar of glass, the large photograph going on under it and under the toolbar">
</picture>

## Components

The controls, windows, toolbars, sidebars, menus and sheets a macOS program is made of, with Liquid Glass, light and dark, and their motion.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="Docs/Images/ControlsDark.webp">
  <img src="Docs/Images/ControlsLight.webp" alt="Buttons, selection, values, fields, toolbars, menus and gauges on six plates over a wallpaper">
</picture>

`Apps/Components` has every one of them, to try.

## Install

It takes Clang, CMake 3.28, Ninja and the Vulkan SDK; on Linux, Wayland and the packages of `Dist/Linux/Dependencies.txt`.

```
cmake --preset windows-package
cmake --build --preset windows-package
cmake --install %LOCALAPPDATA%\GlassierBuild --config Release --prefix <folder>
```

Then a program is four lines of CMake, configured with `-DCMAKE_PREFIX_PATH=<folder>`:

```cmake
cmake_minimum_required(VERSION 3.28)
project(Counter LANGUAGES CXX)
find_package(Glassier 0.1 REQUIRED)
glassier_add_program(Counter Main.cpp)
```

`Apps/Starter` is a whole program to copy. The fonts and symbols of macOS do not come with the kit: CMake says the command that brings them from
Apple's server.

The [documentation](Docs/) has an article for each step and a page for every name: `npm install`, `npm run symbols` and `npm run dev` in `Docs`.

## How it is made

What Glassier draws was read from macOS itself: each function says which one of Apple's it follows, and the pictures are compared with Apple's own.
To work on the kit, start at [AGENTS.md](AGENTS.md).

## License

[Mozilla Public License 2.0](LICENSE): use it in an open or a closed program; what you change in its files stays open.

Nothing of Apple's is in the repository. The fonts, the symbols and the pictures that programs draw are Apple's, under macOS's own license.
Glassier is not made or endorsed by Apple.

The photographs of the Golden Gate in this page are in the public domain ([CC0](https://creativecommons.org/publicdomain/zero/1.0/)): by [Chris Brignola](https://commons.wikimedia.org/wiki/File:Golden_Gate_Sunset._(Unsplash).jpg), [Joseph Barrientos](https://commons.wikimedia.org/wiki/File:Joseph_Barrientos_2015-01-27_(Unsplash_fqmrAEiye1M).jpg), [Umer Sayyam](https://commons.wikimedia.org/wiki/File:Golden_Gate_Bridge_at_Purple_sunset.jpg), [Romain Guy](https://commons.wikimedia.org/wiki/File:Golden_Gate_Reflection_(8379705330).jpg) and [Ben Harritt](https://commons.wikimedia.org/wiki/File:Long_Golden_Sunset_(Unsplash).jpg).
