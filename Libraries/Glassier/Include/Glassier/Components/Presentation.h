#pragma once

#include <Glassier/Components/Alert.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

// What a view presents over its window: popover(isPresented:arrowEdge:content:), sheet(isPresented:onDismiss:content:) and
// alert(_:isPresented:actions:message:), each a modifier of the view it is presented from (Runtime::Element's Popover, Sheet, Alert and
// ConfirmationDialog, which on macOS is an alert that always has a button that cancels). Here they are described; the window that hosts the view shows them (GlassierApp/ViewWindow.h). A presentation that ends by itself writes false to
// its binding. On an iPhone's screen (PhoneScreen.h) a popover is a sheet and a confirmation dialog a menu over its view. A window shows one sheet or alert at a time, and the next when that one is gone; what a sheet's own views present goes over it.
//
// A search field's suggestions are presented too: a list under the field that takes the pointer over itself, and neither the keys nor the rest
// of the window.
namespace Glassier::Components {

enum class PresentationKind : std::uint8_t { Popover, Sheet, Alert, Suggestions, Cover };

// PresentationDetent: a height an iPhone's sheet rests at.
struct PresentationDetent {
    enum class Kind : std::uint8_t { Medium, Large, Fraction, Height };
    Kind kind = Kind::Large;
    double value = 0.0;   // a fraction of the tallest, or points
    static PresentationDetent Medium() { return {Kind::Medium}; }
    static PresentationDetent Large() { return {Kind::Large}; }
    static PresentationDetent Fraction(double of) { return {Kind::Fraction, of}; }
    static PresentationDetent Height(double points) { return {Kind::Height, points}; }
    bool operator==(const PresentationDetent&) const = default;
};
// What a sheet's content asks of an iPhone's sheet, with the modifiers of its name; a Mac's has one size and no grabber.
struct SheetOptions {
    std::optional<std::vector<PresentationDetent>> detents;   // the large one without them
    std::optional<PresentationDetent> selected;   // the program's, and where it is told of another
    std::shared_ptr<const Runtime::Binding<PresentationDetent>> selection;
    std::optional<bool> grabber;   // where there is more than one detent unless told
    std::optional<bool> dismissDisabled;
    std::optional<PresentationDetent> interactiveThrough;   // what is behind takes the pointer up to this one, and is not dimmed
    std::optional<double> cornerRadius;
    bool operator==(const SheetOptions& other) const;
};
struct SheetOptionsKey {
    using Value = SheetOptions;
    static Value DefaultValue() { return {}; }
    static void Reduce(Value& value, const Value& next);
};

struct Presentation {
    Presentation(PresentationKind of, Runtime::Binding<bool> binding) : kind(of), shown(std::move(binding)) {}
    PresentationKind kind;
    Runtime::Binding<bool> shown;
    bool asked = false;                        // the binding's value when the view was described
    std::optional<Runtime::Element> content;   // a popover's and a sheet's
    Runtime::Edge arrow = Runtime::Edge::Top;  // the side of the view a popover's arrow is on
    bool toolbar = false;                      // a sheet that leaves the window's toolbar the pointer and the drags over it
    std::function<void()> dismissed;           // a sheet's onDismiss
    AlertContent alert;
    std::vector<AlertButton> actions;          // an alert's as the program gave them
    bool dialog = false;                       // it is a confirmation dialog
    Runtime::EnvironmentValues environment;    // the presenting view's, for what is presented
};

// A view over what it presents, whose `asked` says whether it is shown.
Runtime::Element Presenting(Runtime::Element view, Presentation presentation);

inline constexpr const char* PresentationKindName = "Presentation";

// The presentations of the views in a list whose root is at `origin`, in its order, and the frames of the views they are presented from.
struct PresentationAt {
    std::uint64_t node = 0;
    std::shared_ptr<const Presentation> what;
    Rect frame;
};
std::vector<PresentationAt> PresentationsOf(Runtime::DrawSpan list, Point origin);

} // namespace Glassier::Components
