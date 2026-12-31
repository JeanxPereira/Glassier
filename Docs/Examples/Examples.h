#pragma once

#include <Glassier/UI.h>

#include <functional>
#include <span>

// An example that has a picture: its name, the picture's size in points, and its view.
struct Example {
    const char* name;
    double width, height;
    std::function<Glassier::UI::Element()> view;
};

std::span<const Example> Examples();
