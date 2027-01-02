#pragma once

#include <Glassier/Runtime/Layout.h>
#include <Glassier/Runtime/View.h>

// A view as an iPhone's screen: its controls are an iPhone's (InterfaceIdiomKey), and what its views present, with the same modifiers as on a Mac, is
// shown on the screen itself, inside the view's frame: a sheet comes up from its foot and follows a finger, a cover hides it whole, an alert is in its
// middle and a confirmation dialog is a menu over the view that asks.
namespace Glassier::Components {

struct PhoneScreen {
    Runtime::Element content;
    Runtime::EdgeInsets safeArea = {};   // what the status bar and the home indicator take of its edges
    double cornerRadius = 0.0;             // of the screen's own corners, which a sheet at its foot goes along; the view is not cut to them
    Runtime::Element body() const;
};

} // namespace Glassier::Components
