#pragma once

#include <Glassier/Components/ActionButton.h>
#include <Glassier/Components/Button.h>
#include <Glassier/Components/ButtonBorderShape.h>
#include <Glassier/Components/Canvas.h>
#include <Glassier/Components/Checkbox.h>
#include <Glassier/Components/ColorPicker.h>
#include <Glassier/Components/ComboBox.h>
#include <Glassier/Components/ContentUnavailableView.h>
#include <Glassier/Components/DatePicker.h>
#include <Glassier/Components/DisclosureGroup.h>
#include <Glassier/Components/Font.h>
#include <Glassier/Components/FontPanel.h>
#include <Glassier/Components/AttributedString.h>
#include <Glassier/Components/Gauge.h>
#include <Glassier/Components/GlassButtonMetrics.h>
#include <Glassier/Components/GlassEffectContainer.h>
#include <Glassier/Components/GroupedForm.h>
#include <Glassier/Components/GroupBox.h>
#include <Glassier/Components/HSplitView.h>
#include <Glassier/Components/Label.h>
#include <Glassier/Components/LevelIndicator.h>
#include <Glassier/Components/Link.h>
#include <Glassier/Components/List.h>
#include <Glassier/Components/MaterialFill.h>
#include <Glassier/Components/Menu.h>
#include <Glassier/Components/NavigationSplitView.h>
#include <Glassier/Components/NavigationStack.h>
#include <Glassier/Components/PageControl.h>
#include <Glassier/Components/Path.h>
#include <Glassier/Components/PathControl.h>
#include <Glassier/Components/CollectionGrid.h>
#include <Glassier/Components/ControlGroup.h>
#include <Glassier/Components/ColumnBrowser.h>
#include <Glassier/Components/PlainButton.h>
#include <Glassier/Components/PopUpButton.h>
#include <Glassier/Components/PhoneScreen.h>
#include <Glassier/Components/Presentation.h>
#include <Glassier/Components/Printing.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/ProgressIndicator.h>
#include <Glassier/Components/PushButton.h>
#include <Glassier/Components/SwipeActions.h>
#include <Glassier/Components/TitlebarAccessory.h>
#include <Glassier/Components/WindowTabs.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/SegmentedControl.h>
#include <Glassier/Components/SidebarList.h>
#include <Glassier/Components/SheetToolbar.h>
#include <Glassier/Components/ShortcutField.h>
#include <Glassier/Components/SliderControl.h>
#include <Glassier/Components/Stepper.h>
#include <Glassier/Components/Switch.h>
#include <Glassier/Components/TabView.h>
#include <Glassier/Components/TableView.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Components/TextEditor.h>
#include <Glassier/Components/SearchSuggestions.h>
#include <Glassier/Components/TextField.h>
#include <Glassier/Components/Idiom.h>
#include <Glassier/Components/ImageWell.h>
#include <Glassier/Components/Ruler.h>
#include <Glassier/Components/ShareLink.h>
#include <Glassier/Components/TokenField.h>
#include <Glassier/Components/Toolbar.h>
#include <Glassier/Components/ToolbarCustomization.h>
#include <Glassier/Components/WindowActions.h>
#include <Glassier/Platform/FileChooser.h>
#include <Glassier/Platform/ImageIo.h>
#include <Glassier/Runtime/Animators.h>
#include <Glassier/Runtime/KeyBindings.h>
#include <Glassier/Runtime/Shared.h>
#include <Glassier/Runtime/Shortcut.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Symbol/Name.h>
#include <Glassier/Types.h>

// What a view is written with, in one header and one namespace: the stacks, the state, the controls, and short names that read as SwiftUI's
// leading-dot members do: `VStack(Leading, 22, ...)`, `.ControlSize(Large)`, `.ButtonStyle(GlassProminent)`. A page writes
// `using namespace Glassier::UI;` alone, or beside the Runtime and Components it uses more of. GlassierApp/ViewWindow.h puts it in a window.
namespace Glassier::UI {

using Glassier::Appearance;
using Glassier::Color;
using Glassier::Image;
using Glassier::LoadImageFile;
using Glassier::Point;
using Glassier::Rect;
using Glassier::Size;
using Glassier::operator""_symbol;

using Runtime::AccessibilityAdjustment;
using Runtime::AccessibilityChildren;
using Runtime::AccessibilityTraits;
using Runtime::Alignment;
using Runtime::Animation;
using Runtime::Binding;
using Runtime::BlendMode;
using Runtime::ContentMarginPlacement;
using Runtime::ContentMode;
using Runtime::CustomLayout;
using Runtime::DragGesture;
using Runtime::MagnifyGesture;
using Runtime::RotateGesture;
using Runtime::TransformGesture;
using Runtime::TransformValue;
using Runtime::DragValue;
using Runtime::Edge;
using Runtime::HorizontalEdge;
using Runtime::EdgeSet;
using Runtime::Element;
using Runtime::Env;
using Runtime::ForEach;
using Runtime::Move;
using Runtime::Grid;
using Runtime::GridItem;
using Runtime::GridRow;
using Runtime::GeometryProxy;
using Runtime::GeometryReader;
using Runtime::Gesture;
using Runtime::HStack;
using Runtime::ChangeKeyBindings;
using Runtime::Command;
using Runtime::CubicKeyframe;
using Runtime::KeyframeAnimator;
using Runtime::KeyframeTimeline;
using Runtime::KeyframeTrack;
using Runtime::LinearKeyframe;
using Runtime::MoveKeyframe;
using Runtime::PhaseAnimator;
using Runtime::Placement;
using Runtime::ProposedSize;
using Runtime::Rotation3DOptions;
using Runtime::SpringKeyframe;
using Runtime::Key;
using Runtime::KeyboardSettings;
using Runtime::KeyboardShortcut;
using Runtime::KeyBindings;
using Runtime::KeyCommand;
using Runtime::ModifierKey;
using Runtime::Option;
using Runtime::ProgramKeyBindings;
using Runtime::SetKeyboardSettings;
using Runtime::Shift;
using Runtime::ShortcutStyle;
using Runtime::System;
using Runtime::UseKeyCommands;
using Runtime::KeyModifiers;
using Runtime::KeyPhase;
using Runtime::KeyPress;
using Runtime::LazyHGrid;
using Runtime::LazyHStack;
using Runtime::LazyVGrid;
using Runtime::LazyVStack;
using Runtime::LayoutChild;
using Runtime::LayoutContext;
using Runtime::LayoutSpec;
using Runtime::LongPressGesture;
using Runtime::ScrollBounceBehavior;
using Runtime::ScrollGeometry;
using Runtime::ScrollIndicatorVisibility;
using Runtime::ScrollMotion;
using Runtime::ScrollTargetBehavior;
using Runtime::ScrollThreshold;
using Runtime::ScrollTransitionConfiguration;
using Runtime::ScrollTransitionOptions;
using Runtime::ScrollTransitionPhase;
using Runtime::ScrollViewProxy;
using Runtime::ScrollViewReader;
using Runtime::Shared;
using Runtime::Spacer;
using Runtime::State;
using Runtime::TapGesture;
using Runtime::Carried;
using Runtime::Carries;
using Runtime::Transfer;
using Runtime::DropDelegate;
using Runtime::DropOperation;
using Runtime::Transition;
using Runtime::UnitPoint;
using Runtime::ViewDimensions;
using Runtime::VisualEffect;
using Runtime::ViewThatFits;
using Runtime::ViewThatFitsOptions;
using Runtime::VStack;
using Runtime::WithAnimation;
using Runtime::ZStack;

using Platform::FileKind;
using Components::ActionButton;
using Components::AlertButton;
using Components::AlertButtonRole;
using Components::Canvas;
using Components::CanvasOptions;
using Components::CanvasSymbol;
using Components::CanvasText;
using Components::Checkbox;
using Components::ColorPicker;
using Components::ColorPickerOptions;
using Components::ColorWellStyle;
using Components::ComboBox;
using Components::ContentUnavailableView;
using Components::DatePicker;
using Components::DatePickerElements;
using Components::DateValue;
using Components::DismissKey;
using Components::DisclosureGroup;
using Components::Divider;
using Components::EditedSearchField;
using Components::FillMaterial;
using Components::AttributedString;
using Components::AttributedTextSelection;
using Components::TextAttributes;
using Components::TextTrait;
using Components::HasTrait;
using Components::SetTrait;
using Components::Font;
using Components::FontDesign;
using Components::FontPanel;
using Components::FontPicker;
using Components::FontWeight;
using Components::FormCellRow;
using Components::FormRow;
using Components::FormSection;
using Components::Gauge;
using Components::GaugeOptions;
using Components::GaugeStyle;
using Components::Glass;
using Components::GlassEffectContainer;
using Runtime::GlassEffectTransition;
using Runtime::Namespace;
using Runtime::MatchedGeometryOptions;
using Runtime::MatchedGeometryProperties;
using Components::GroupedFormView;
using Components::Gradient;
using Components::GraphicsContext;
using Components::GroupBox;
using Components::HierarchicalLevel;
using Components::HSplitView;
using Components::KeyBindingsForm;
using Components::KeyBindingsOptions;
using Components::Label;
using Components::LabelStyle;
using Components::CollectionGrid;
using Components::CollectionGridOptions;
using Components::CollectionHighlight;
using Components::CollectionItemState;
using Components::CollectionSection;
using Components::List;
using Components::ListRowSeparatorLeading;
using Components::ListStyle;
using Components::MenuButton;
using Components::MenuItem;
using Components::Destination;
using Components::NavigationKey;
using Components::NavigationLink;
using Components::NavigationPath;
using Components::NavigationSplitView;
using Components::NavigationStack;
using Components::TitleDisplayMode;
using Components::OpenURLAction;
using Components::OpenURLKey;
using Components::OpenWindowAction;
using Components::ReduceMotionKey;
using Components::OpenWindowKey;
using Components::OutlineItem;
using Components::OutlineItems;
using Components::Path;
using Components::LevelIndicator;
using Components::LevelIndicatorOptions;
using Components::LevelIndicatorStyle;
using Components::HelpLink;
using Components::Link;
using Components::BrowserItem;
using Components::ColumnBrowser;
using Components::ColumnBrowserOptions;
using Components::ContentTransition;
using Components::PathControl;
using Components::PathControlOptions;
using Components::PathStyle;
using Components::PathItem;
using Components::Picture;
using Components::PlainButton;
using Components::PlainTextField;
using Components::PopUpButton;
using Components::ProgressBar;
using Components::PushButton;
using Components::ToggleButton;
using Components::FindIn;
using Components::FindMatches;
using Components::FindMatching;
using Components::FindOptions;
using Components::ImageScaling;
using Components::ImageWell;
using Components::ImageWellOptions;
using Components::Ruler;
using Components::RulerMarker;
using Components::RulerOptions;
using Components::RulerUnit;
using Components::SharedItems;
using Components::ShareLink;
using Components::ShareMenu;
using Components::SwipeAction;
using Components::ComboButton;
using Components::ComboButtonStyle;
using Components::ControlGroup;
using Components::ControlGroupItem;
using Components::SearchScopeActivation;
using Components::WindowTab;
using Components::WindowTabOptions;
using Components::RadioButton;
using Components::ScrollContainer;
using Components::SearchSuggestion;
using Components::SegmentedControl;
using Components::SegmentedControlMorphology;
using Components::Shape;
using Components::ShapeKind;
using Components::SidebarItem;
using Components::SidebarList;
using Components::SidebarSection;
using Components::SheetToolbarItems;
using Components::ShortcutField;
using Components::ShortcutFieldOptions;
using Components::Slider;
using Components::Spinner;
using Components::Stepper;
using Components::StrokeStyle;
using Components::Switch;
using Components::SymbolImage;
using Components::Table;
using Components::TableColumn;
using Components::TableCell;
using Components::TableCustomization;
using Components::TableOptions;
using Components::TableRow;
using Components::TableSort;
using Components::TabView;
using Components::Tab;
using Components::TabViewOptions;
using Components::TabBarMinimizeBehavior;
using Components::PageControl;
using Components::PageControlBackground;
using Components::PagedTabView;
using Components::PhoneScreen;
using Components::PresentationDetent;
using Components::PageIndexDisplay;
using Components::Text;
using Components::DynamicTypeSize;
using Components::DynamicTypeSizeKey;
using Components::InterfaceIdiom;
using Components::InterfaceIdiomKey;
using Components::TextCase;
using Components::TextRun;
using Components::TextStyle;
using Components::TextAlignment;
using Components::TextEditor;
using Components::SecureField;
using Components::TextField;
using Components::TokenField;
using Components::Toolbar;
using Components::VSplitView;
using Components::PrintDocument;
using Components::ToolbarCustomization;
using Components::ToolbarGroup;
using Components::ToolbarFlexibleSpace;
using Components::ToolbarMenuItem;
using Components::ToolbarSymbolItem;
using Components::ToolbarTitle;
using Components::WindowToolbarItem;

// What a DatePicker edits, joined with `|`.
using Components::YearMonthDay, Components::HourMinute, Components::HourMinuteSecond;

inline constexpr Runtime::HorizontalAlignment Leading = Runtime::HorizontalAlignment::Leading;
inline constexpr Runtime::HorizontalAlignment Trailing = Runtime::HorizontalAlignment::Trailing;
inline constexpr Runtime::VerticalAlignment Top = Runtime::VerticalAlignment::Top;
inline constexpr Runtime::VerticalAlignment Bottom = Runtime::VerticalAlignment::Bottom;
inline constexpr Runtime::VerticalAlignment FirstTextBaseline = Runtime::VerticalAlignment::FirstTextBaseline;
inline constexpr Runtime::VerticalAlignment LastTextBaseline = Runtime::VerticalAlignment::LastTextBaseline;

// `.center`: either axis's, or both.
struct CenterName {
    constexpr operator Runtime::HorizontalAlignment() const { return Runtime::HorizontalAlignment::Center; }
    constexpr operator Runtime::VerticalAlignment() const { return Runtime::VerticalAlignment::Center; }
    constexpr operator Runtime::Alignment() const { return Runtime::Alignment::Center(); }
};
inline constexpr CenterName Center{};

inline constexpr Components::ControlSize Mini = Components::ControlSize::Mini;
inline constexpr Components::ControlSize Regular = Components::ControlSize::Regular;
inline constexpr Components::ControlSize ExtraLarge = Components::ControlSize::ExtraLarge;
inline constexpr Components::ImageScale Medium = Components::ImageScale::Medium;

inline constexpr Components::ContentTransition SymbolReplace = Components::ContentTransition::SymbolReplace;

// `.small` and `.large`: a control size or an image scale.
struct SmallName {
    constexpr operator Components::ControlSize() const { return Components::ControlSize::Small; }
    constexpr operator Components::ImageScale() const { return Components::ImageScale::Small; }
};
inline constexpr SmallName Small{};
struct LargeName {
    constexpr operator Components::ControlSize() const { return Components::ControlSize::Large; }
    constexpr operator Components::ImageScale() const { return Components::ImageScale::Large; }
};
inline constexpr LargeName Large{};

// `.glass` and `.glass(Glass)`.
struct GlassStyleName {
    operator Components::ButtonStyle() const { return Components::ButtonStyle::GlassStyle(); }
    Components::ButtonStyle operator()(Components::Glass glass) const { return Components::ButtonStyle::GlassStyle(std::move(glass)); }
};
inline constexpr GlassStyleName GlassStyle{};

// `.glassProminent`.
struct GlassProminentName {
    operator Components::ButtonStyle() const { return Components::ButtonStyle::GlassProminent(); }
};
inline constexpr GlassProminentName GlassProminent{};

// `.plain`.
struct PlainName {
    operator Components::ButtonStyle() const { return Components::ButtonStyle::Plain(); }
};
inline constexpr PlainName Plain{};

// `.bordered`, `.borderedProminent`, `.accessoryBar` and `.accessoryBarAction`.
struct BorderedName {
    operator Components::ButtonStyle() const { return Components::ButtonStyle::Bordered(); }
};
inline constexpr BorderedName Bordered{};
struct BorderedProminentName {
    operator Components::ButtonStyle() const { return Components::ButtonStyle::BorderedProminent(); }
};
inline constexpr BorderedProminentName BorderedProminent{};
struct AccessoryBarName {
    operator Components::ButtonStyle() const { return Components::ButtonStyle::AccessoryBar(); }
};
inline constexpr AccessoryBarName AccessoryBar{};
struct AccessoryBarActionName {
    operator Components::ButtonStyle() const { return Components::ButtonStyle::AccessoryBarAction(); }
};
inline constexpr AccessoryBarActionName AccessoryBarAction{};

inline constexpr Components::ButtonBorderShape Circle{Components::ButtonBorderShape::Kind::Circle, 0.0};
inline constexpr Components::ButtonBorderShape Capsule{Components::ButtonBorderShape::Kind::Capsule, 0.0};
// `.rect(cornerRadius:)`.
//@own: a shape with corners of a radius
inline Components::ButtonBorderShape RoundedRectangle(double radius) { return Components::ButtonBorderShape::RoundedRectangle(radius); }

} // namespace Glassier::UI
