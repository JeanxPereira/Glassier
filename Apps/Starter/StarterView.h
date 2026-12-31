#pragma once

#include <Glassier/UI.h>
#include <Starter/Strings.h>

struct StarterView {
    Glassier::UI::State<int> count = 0;
    Glassier::UI::Element body() {
        using namespace Glassier::UI;
        using namespace Starter::Literals;
        return VStack(Center, 16, Text("Pressed %lld times"_localized(*count)), ActionButton("Press"_localized, [*this] { count += 1; }).ButtonStyle(GlassProminent));
    }
};
