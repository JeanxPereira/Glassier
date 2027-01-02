#pragma once

// What the views of an iPhone's screen present, drawn in the screen's own tree: sheets, covers, alerts and action menus (Notes: UIKit\Sheet24B156.md).
//
// Seams: PhoneAlertText (the texts are set as far from each other as their fonts' lines say, without the baselines' scaling), ActionMenuMorph (the menu
// grows from the middle of what it is over, as a popover without a source to turn into does: the zoom that turns one into the other is not read),
// ActionMenuPlace (over its source and inside the margins of the screen; where UIKit puts one that has more than one place is not read).
#include <Glassier/Components/Presentation.h>
#include <Glassier/Runtime/Animation.h>
#include <Glassier/Runtime/View.h>

#include <functional>
#include <memory>
#include <vector>

namespace Glassier::Components {

// A view that presents, as long as its node lives.
struct PhoneSource {
    std::shared_ptr<const Presentation> what;
};
struct PhonePresented {
    std::shared_ptr<PhoneSource> source;
    std::shared_ptr<const Presentation> what;
    Rect frame;   // the presenting view's, in the tree
    bool operator==(const PhonePresented& other) const;
};
// What the views below present now, in their order.
struct PhonePresentedKey {
    using Value = std::vector<PhonePresented>;
    //@own: nothing
    static Value DefaultValue() { return {}; }
    //@own: one after the other
    static void Reduce(Value& value, const Value& next) { value.insert(value.end(), next.begin(), next.end()); }
};

// Whether the views around are on a sheet, whose ground is the elevated one.
struct PhoneElevatedKey {
    using Value = bool;
    static Value DefaultValue() { return false; }
};
// Whether the views around are an iPhone's screen, which shows what they present.
struct PhoneStageKey {
    using Value = bool;
    static Value DefaultValue() { return false; }
};

// A view and, over it and as large as it, what its views present.
Runtime::Element PhoneStage(Runtime::Element content, Runtime::EdgeInsets safeArea, double cornerRadius);
// The part of a presenting view that says what it presents.
Runtime::Element PhonePresents(Presentation presentation);

// UIView's spring of a duration and a damping ratio, as SwiftUI's words.
Runtime::Animation SpringOver(double duration, double damping);

// An alert's panel, or an action menu's without the buttons that cancel; `ended` is told after a button's action.
Runtime::Element PhoneDialog(const AlertContent& content, bool menu, std::function<void()> ended);
// Where a menu of a size goes on a screen, over what it is presented from.
Rect PlaceActionMenu(Size menu, const Rect& source, Size screen, const Runtime::EdgeInsets& margins);

} // namespace Glassier::Components
