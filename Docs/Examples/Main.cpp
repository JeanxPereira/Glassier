// DocsExamples <folder> --light|--dark [--only Name | --half 0|1]: a picture of each example at twice its size, <Name>-light.png or <Name>-dark.png, over
// the colour the site gives a picture.
#include "Examples.h"

#include <GlassierApp/App.h>
#include <GlassierApp/Dump.h>
#include <GlassierApp/ViewWindow.h>

#include <Glassier/Components/Primitives.h>
#include <Glassier/Runtime/KeyBindings.h>

#include <cstdio>
#include <filesystem>
#include <string>

using namespace Glassier;

int main(int argc, char** argv) {
    const App::Arguments given(argc, argv);
    const std::filesystem::path resources = App::FindAssets();
    if (argc < 3 || resources.empty()) return std::fprintf(stderr, "DocsExamples: <folder> --light|--dark, with Assets from ExtractApple\n"), 2;
    const bool dark = given.Has("--dark");
    // The commands the pages of the shortcuts name, kept in no preferences.
    Runtime::UseKeyCommands("", {{"note.new", "New Note", "Notes", {{Runtime::Key::N}}}, {"note.find", "Find", "Notes", {{Runtime::Key::F}}}});
    const float grey = dark ? 0x1d / 255.0f : 0xf5 / 255.0f, blue = dark ? 0x1f / 255.0f : 0xf7 / 255.0f;
    const std::string only = given.Value("--only").value_or("");
    const std::size_t half = given.Value("--half").value_or("") == "1" ? 1 : 0;
    std::size_t place = 0;
    for (const Example& example : Examples()) {
        if (!only.empty() ? only != example.name : given.Has("--half") && place++ % 2 != half) continue;
        std::string picture = (std::filesystem::path(argv[1]) / (std::string(example.name) + (dark ? "-dark.png" : "-light.png"))).string();
        std::string words[] = {argv[0], "--dump", picture, "--scale", "2", "--settle", "0", "--language", "en", dark ? "--dark" : "--light"};
        std::vector<char*> each;
        for (std::string& word : words) each.push_back(word.data());
        const App::Arguments arguments(static_cast<int>(each.size()), each.data());
        UI::Element view = UI::ZStack(UI::Center, Components::Shape(Components::ShapeKind::Rectangle, Color{grey, grey, blue, 1.0f}), example.view());
        if (const int failed = App::DumpContent(arguments, resources, App::ViewContent(resources, std::move(view)), {example.width, example.height}, "DocsExamples")) return failed;
    }
    return 0;
}
