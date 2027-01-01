# AGENTS.md

## What Glassier is

Liquid Glass as macOS 27 draws it, in C++, with full control over the effect, and macOS components
portable enough to build a window and an interface that look and behave like macOS's. Windows
first, Linux second.

## Provenance

Every function in `Libraries/Glassier` (except under `Include/`) carries exactly one mark on the line above its signature:

- `//@re D <Image> <symbol>` : the function or datum was read from Apple's binary. `<Image>` is
  the image name (`QuartzCore`), `<symbol>` the symbol as the binary names it.
- `//@own: <why>` : no Apple counterpart; say why in a few words.

No other spelling is accepted. Implement only what has been read: no value, constant or branch
without a reading behind it. An unread value stays an open seam, never a placeholder.

## Evidence

Evidence is outside this repository: `Glassier-Evidence` (notes, plans, designs, the `re` reader tool), whose files the comments
name, and the corpus of Apple's binaries it reads. Neither is needed to build or to test.

Apple's files are never committed. `Assets/` (gitignored, or `GLASSIER_ASSETS`) holds them at their macOS paths,
copied by `Tools/ExtractApple --root <macOS root>`; what Glassier does not read in place yet sits under
`Assets/Extracted/`. Parity references for the tests live outside the repository, in `GLASSIER_REFERENCES` (else
`%LOCALAPPDATA%\GlassierReferences`).

## Layout

- `Libraries/Glassier/Include/Glassier/` public headers, a flat folder for each layer, with the sources in a folder of the same name: `Platform/` what
  the system gives (files, preferences, pictures), `Asset/` Apple's formats and words, `Text/`, `Symbol/`, `Icon/`, `Render/` the device, layers and
  kernels, `Material/` the glass, `Runtime/` views, state, layout and motion, `Window/` windows and their frame, `Components/` the controls. A header that no
  program needs lies beside its source and is included from the library's folder (`"Render/Graph.h"`).
- `Libraries/ThirdParty/` pinned dependencies (FetchContent, commit hashes).
- `CMake/` what a program is built with, from this tree and from the installed package alike (`GlassierProgram.cmake`, `GlassierStrings.cmake`,
  `GlassierKernels.cmake`), and the package itself (`GlassierInstall.cmake`, `GlassierConfig.cmake.in`): the kit without the shell, the programs or anything of
  Apple's. A new dependency of the kit goes in it too. `Apps/Starter` is the package's template: its files name nothing of this tree.
- `Libraries/GlassierApp/` what every program repeats: resources, theme, options, errors, a window of its own; `ViewWindow.h` puts a view in one,
  `Application.h` is a program of several windows on one thread.
  Any program run with `--inspect` tells the mistakes of its layout on stderr and shows its views' frames over the window (Control-Shift-I; `Inspector.h`, the
  rules in `Runtime/Inspect.h`); `GLASSIER_INSPECT` set, every program tells them. With `--dump` too: run it over a layout that changed.
- The system's own surfaces (the Dock, Spotlight, the menu bar) and the bench are in a repository beside this one, `Glassier-Shell`, which takes this tree
  in by `add_subdirectory`. Nothing here knows of it; what a program of any kind would use belongs here. A header that changes is changed there too.
- `Apps/` what shows the kit: `Components`, every control in a window, and `Starter`. A program takes only what a user would ask of it; what looks at it
  (pictures, times, samples) is a check of its own beside it (`Check.cpp`, `StarterCheck`), which stays in the build tree.
- `Tools/SymbolNames/` reads the names of the system's symbols while the build runs. A symbol is written `"play.fill"_symbol` (`Glassier/Symbol/Name.h`):
  a name that is not in the catalogs does not compile, and each one used is kept in the program's `.glsym` section.
- `Tools/Strings/` compiles a program's String Catalog (`glassier_strings` in its CMake) to `"..."_localized` and a table inside the program
  (`Glassier/Asset/Strings.h`). Apple's own words are looked up in its bundles instead (`Glassier/Asset/Bundle.h`).
- `Libraries/Shard/` and `Tools/Shard/` bring what a program must have of macOS from Apple's own server, and only the blocks of the system's image that
  hold it. A path of Apple's is written `Asset::File<"System/...">()` or told by `Asset::Uses<...>()` (`Glassier/Asset/Locations.h`): it is kept in
  the program's `.glfile` section. After the link `Shard Recipe` reads both sections and leaves `<program>.shard` beside the program: blocks, offsets
  and marks, nothing of Apple's, in a binary file (`Libraries/Shard/Recipe.cpp` says its layout; `Shard Show` prints one in words). `App::ReadyAssets` fetches what is missing at the first opening. `Tools/Shard/Maps/<build>.shard` is the map of a
  whole release, made by `Shard Map`; `Shard Fetch <map> <root>` fills an assets root for building.
- `Docs/` the documentation's site: Next.js over Fumadocs' core, drawn after Apple's documentation. `npm install`, then `npm run build` in it leaves the site in
  `Docs/out`; `npm run symbols` and `npm run dev` serve it at `127.0.0.1:4310`. The names and their declarations are read from the headers of `Glassier/UI.h` by Clang
  (`Scripts/Symbols.mjs`), `Content/Reference.yaml` has their groups and one sentence for each (a public name that is not in it stops the build), and the written
  texts are `Content/Articles/*.mdx` and `Content/Reference/<Name>.mdx`; `Content/Modifiers.yaml` has the groups and sentences of Element's modifiers, whose texts are
  `Content/Reference/Element/<Name>.mdx`. `npm run examples` compiles every example of the reference in the build tree and
  draws, from the example itself, the picture of each fence that names one (`Scripts/Examples.mjs`, `Docs/Examples/`). No text, picture, icon or font of Apple's goes in it.
- `Tests/` doctest, in a folder for each part of the library (`WithAssets/` reads Apple's files); `Tools/ReLint/` the provenance lint.
- Platform code is in a folder of its system beside what they share, in every library and program: `Window/WindowRenderer.cpp`, `Window/Windows/WindowHost.cpp`,
  `Window/Linux/WindowHost.cpp`.

## Build and test

```
cmake --preset windows
cmake --build --preset windows-release
ctest --preset windows-release
```

On Windows the build tree is `%LOCALAPPDATA%\GlassierBuild`, never inside the repository, and the Release programs
go to `%LOCALAPPDATA%\Glassier\Apps`, one folder for every program over Glassier. ReLint, the provenance lint, is
`Tools\ReLint\Release\ReLint.exe` in the build tree, run with the repository's root as its argument.

Once per clone: `git config core.hooksPath .githooks` (the pre-commit hook runs ReLint when built).
On Linux: `cmake --preset linux`, then `cmake --build --preset linux-release`; what it needs is in `Dist/Linux/Dependencies.txt`. The build
tree is `~/.cache/GlassierBuild` and the programs go to `~/.local/share/Glassier/Apps`. The window is Wayland's only, and an overlay over
the desktop needs a compositor with `wlr-layer-shell`. Every program, the tools and the tests are built there (`ctest --preset linux-release`);
the few tests `Tests/CMakeLists.txt` leaves out are Windows only.
What is judged to the bit is judged on the graphics card it was measured on (`Tests/ReferenceGpu.h`).
The compiler is Clang, `-std=c++26`, warnings are errors. MSVC is refused at configure.
Test only logic (state, motion, layout engines, hit testing) and pixels or values against Apple's (judged,
bit for bit, reference frames). A constant read from the binary, a measurement or a colour of a surface gets no test:
the capture against the reference checks it.
A case that lacks a reference, an asset or the graphics card says so through `Unverified()` (`Tests/Unverified.h`) and fails, unless
`GLASSIER_TESTS_ALLOW_SKIP` is set.

## Commits

- Message: `<Area>: <what> -- <detail>`, blank line before a body.
- Stage by explicit file path, never `git add -A` or `git add .`. Push every commit at once.
- Never rewrite history.
- No credit or co-authorship for tools or assistants anywhere: messages, docs, code, comments.
- The only markdown files are `README.md`, `AGENTS.md` and `CLAUDE.md`.

## Language

Code, comments, docs, commit messages and file names are in English. Folders and source files are
PascalCase, except tool config files that require their own names.
