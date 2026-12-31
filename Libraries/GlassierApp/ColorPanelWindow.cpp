#include <GlassierApp/App.h>
#include <GlassierApp/ColorPanelWindow.h>
#include <GlassierApp/Window.h>

#include <Glassier/Asset/Bundle.h>
#include <Glassier/Asset/Catalog.h>
#include <Glassier/Asset/ColorList.h>
#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/ColorPanel.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/MenuOverlay.h>
#include <Glassier/Platform/Preferences.h>
#include <GlassierAppWords/Strings.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

namespace Glassier::App {

using namespace GlassierAppWords;

namespace C = Glassier::Components;
namespace Prefs = Platform::Preferences;

struct ColorPanelWindow::Shared {
    std::mutex mutex;
    std::optional<Color> pending;   // a colour an owner gave the open panel, taken on its next frame
    C::ColorPanelOwners owners;
    std::function<void()> followOwners;   // the open panel's opacity row shown or hidden for them, on its thread
};

namespace {

double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// The application's own defaults, where NSColorPanel keeps NSColorPanelMode and the sliders picker its keys.
constexpr std::string_view kColorsDomain = "com.glassier.colors";

// NSColorPanelMode: GrayModeColorPanel 0, RGB 1, CMYK 2, HSB 3 (the sliders), CustomPalette 4 (image), ColorList 5 (palettes), Wheel 6,
// Crayon 7 (pencils).
struct PanelMode {
    C::ColorPanelPicker picker = C::ColorPanelPicker::Wheel;
    std::optional<C::ColorSlidersMode> sliders;
};

std::optional<long> IntegerDefault(std::string_view key) {
    const std::optional<Asset::Value> value = Prefs::CopyValue(kColorsDomain, key);
    if (!value) return std::nullopt;
    if (value->kind == Asset::Value::Kind::Integer) return static_cast<long>(value->integer);
    if (value->kind == Asset::Value::Kind::String) {
        char* end = nullptr;
        const long n = std::strtol(value->text.c_str(), &end, 10);
        if (end != value->text.c_str()) return n;
    }
    return std::nullopt;
}

void SaveString(std::string_view key, long n) {
    Asset::Value value;
    value.kind = Asset::Value::Kind::String, value.text = std::to_string(n);
    std::string error;
    if (!Prefs::SetValue(kColorsDomain, key, value, &error)) std::fprintf(stderr, "Colors: %s\n", error.c_str());
}

// NSColorPickerPageableNameListDefaults: a version digit, then the list's name ("1Apple" when absent: the first character dropped).
//@re D AppKit -[NSColorPickerPageableNameList restoreDefaults]
std::string SavedPaletteName() {
    const std::optional<Asset::Value> value = Prefs::CopyValue(kColorsDomain, "NSColorPickerPageableNameListDefaults");
    const std::string text = value && value->kind == Asset::Value::Kind::String ? value->text : std::string("1Apple");
    return text.size() > 1 ? text.substr(1) : std::string("Apple");
}

// The lists NSColorList finds: System first (+initialize's _loadSystemScreenColorList), then each .clr of the Colors folders, Apple put
// first and the others after, a name taken once. Only the system domain's folder is on this machine; its directory order is not read
// (seam ColorListOrder): by name. Each list's title and its colours' titles are its loctable's (the key when it has none); the list System
// re-resolves each key to the system colour of that name (_NSSystemColorValidate), from Aqua's and DarkAqua's catalogs.
//@re D AppKit +[NSColorList availableColorLists]
std::vector<C::ColorPalette> ReadPalettes(const std::filesystem::path& resources) {
    const std::filesystem::path folder = Asset::SystemColorLists(resources);
    std::vector<std::filesystem::path> files{folder / "System.clr"};
    std::vector<std::filesystem::path> found;
    std::error_code ignored;
    for (const auto& entry : std::filesystem::directory_iterator(folder, ignored))
        if (entry.path().extension() == ".clr" || entry.path().extension() == ".color") found.push_back(entry.path());
    std::sort(found.begin(), found.end());
    for (const std::filesystem::path& file : found) {
        if (std::find_if(files.begin(), files.end(), [&](const auto& f) { return f.stem() == file.stem(); }) != files.end()) continue;
        if (file.stem() == "Apple") files.insert(files.begin(), file);
        else files.push_back(file);
    }
    std::string error;
    const Asset::Catalog* light = Asset::SharedCatalog(Asset::AquaCatalog(resources), &error);
    const Asset::Catalog* dark = Asset::SharedCatalog(Asset::DarkAquaCatalog(resources), &error);
    std::vector<C::ColorPalette> palettes;
    for (const std::filesystem::path& file : files) {
        const std::optional<Asset::ColorList> list = Asset::ReadColorList(file, &error);
        if (!list) continue;
        const std::unique_ptr<Asset::Bundle> bundle = Asset::Bundle::Open(file, &error);
        const auto localized = [&](const std::string& key) { return bundle ? bundle->Localized(key, {}, list->name).text : key; };
        C::ColorPalette palette;
        palette.name = list->name, palette.title = localized(list->name);
        for (const Asset::NamedColor& c : list->colors) {
            C::ColorPaletteEntry entry;
            entry.key = c.name, entry.title = localized(c.name);
            if (list->name == "System") {
                if (light) entry.light = light->SystemColor(c.name);
                if (dark) entry.dark = dark->SystemColor(c.name);
            } else {
                entry.light = entry.dark = c.color;
            }
            palette.colors.push_back(std::move(entry));
        }
        palettes.push_back(std::move(palette));
    }
    if (!error.empty()) std::fprintf(stderr, "Colors: %s\n", error.c_str());
    return palettes;
}

// The table's colours in an appearance: controlBackgroundColor, secondarySelectedControlColor, controlTextColor and tertiaryLabelColor from
// the catalog; the emphasized text alternateSelectedControlTextColor, which +[NSDynamicSystemColor alternateSelectedControlTextColor]
// answers with whiteColor.
//@re D AppKit -[NSCell _textAttributesWithInteriorBackgroundStyle:]
std::shared_ptr<const C::ColorPaletteLook> PaletteLook(const Asset::Catalog* catalog, Appearance appearance) {
    auto look = std::make_shared<C::ColorPaletteLook>();
    const auto named = [&](const char* name) { return catalog ? catalog->SystemColor(name).value_or(Color{}) : Color{}; };
    look->background = named("controlBackgroundColor");
    look->unemphasized = named("secondarySelectedControlColor");
    look->text = named("controlTextColor");
    look->rim = named("tertiaryLabelColor");
    look->emphasizedText = {1.0f, 1.0f, 1.0f, 1.0f};
    look->emphasized = C::AlternateSelectedControlColor(C::AccentColor(appearance), appearance);
    return look;
}

PanelMode SavedPanelMode() {
    PanelMode mode;
    switch (IntegerDefault("NSColorPanelMode").value_or(-1)) {
    case 0: case 1: case 2: case 3:
        mode.picker = C::ColorPanelPicker::Sliders, mode.sliders = static_cast<C::ColorSlidersMode>(*IntegerDefault("NSColorPanelMode"));
        break;
    case 4: mode.picker = C::ColorPanelPicker::Image; break;
    case 5: mode.picker = C::ColorPanelPicker::Palettes; break;
    case 7: mode.picker = C::ColorPanelPicker::Pencils; break;
    default: break;
    }
    return mode;
}

// The panel's content under its title bar: the toolbar's items with the selection's glass, the picker and the opacity row in a hosting
// view, the well and the swatch strip.
class ColorPanelSurface {
public:
    ColorPanelSurface(std::filesystem::path resources, std::shared_ptr<ColorPanelWindow::Shared> shared, Color color, std::function<void(Size)> resize)
        : resources_(std::move(resources)), shared_(std::move(shared)), resize_(std::move(resize)) {
        // The sliders picker's own sub-mode (NSColorPickerSlidersDefaults, a string; grey when absent) and the RGB entry mode
        // (NSColorPickerPreferredRGBEntryMode: 2 unless 3 or 20).
        const long sliders = IntegerDefault("NSColorPickerSlidersDefaults").value_or(0);
        if (sliders >= 0 && sliders <= 3) slidersMode_ = static_cast<C::ColorSlidersMode>(sliders);
        const long entry = IntegerDefault("NSColorPickerPreferredRGBEntryMode").value_or(2);
        entryMode_ = entry == 3 ? C::ColorEntryMode::Word : entry == 20 ? C::ColorEntryMode::Float : C::ColorEntryMode::Byte;
        const PanelMode saved = SavedPanelMode();
        picker_ = saved.picker;
        if (saved.sliders) slidersMode_ = *saved.sliders;
        opacity_ = shared_->owners.Opacity();
        Take(color);
    }

    C::ColorPanelPicker Picker() const { return picker_; }
    bool Opacity() const { return opacity_; }

    // The opacity row comes and goes with what the owners take: the colour opaque without it, the window's height changed by the row's, its top
    // kept (_resizeWindowForTopStackViewHeightChange:).
    //@re D AppKit -[NSColorPanel _setShowAlpha:]
    void FollowOwners() {
        const bool opacity = shared_->owners.Opacity();
        if (opacity == opacity_) return;
        const double delta = C::ColorPanelBody(picker_, opacity).height - C::ColorPanelBody(picker_, opacity_).height;
        opacity_ = opacity;
        if (!opacity) value_.alpha = 1.0;
        Renew();
        if (resize_) resize_({body_.width, body_.height + delta});
    }

    WindowContent Content() {
        WindowContent content;
        content.layers = [this](Platform::WindowRenderer& renderer, Render::Layer& parent, Size body, double scale, Appearance appearance,
                                std::string* error) { return Layers(renderer, parent, body, scale, appearance, error); };
        content.active = [this](bool active) { active_ = active; };
        content.moving = [this] {
            return menus_.NeedsFrame() || (hosting_ && hosting_->NeedsFrame());
        };
        content.scroll = [this](const Platform::ScrollEvent& event) { Scroll(event); };
        content.wake = [this]() -> std::optional<double> { return hosting_ ? hosting_->NextBlink() : std::nullopt; };
        content.pointer = [this](const Platform::PointerEvent& event) { return Pointer(event); };
        content.key = [this](Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
            if (menus_.Open()) {
                menus_.OnKey(key, phase, Now());
                return true;
            }
            return hosting_ && hosting_->OnKey(key, phase, modifiers);
        };
        content.text = [this](const std::string& utf8) {
            if (hosting_) hosting_->Input().Text(utf8);
        };
        content.composition = [this](const std::string& utf8, std::size_t caret) {
            if (hosting_) hosting_->Input().Composition(utf8, caret);
        };
        content.caret = [this] { return hosting_ && !menus_.Open() ? hosting_->Input().Caret() : std::nullopt; };
        content.overText = [this](Point point) { return hosting_ && hosting_->Input().OverText(point); };
        content.takesPointer = [this](Point point) {
            if (menus_.Open() || (hosting_ && hosting_->Input().Takes(point))) return true;
            const C::ColorPanelLayout layout = C::ColorPanelLayoutOf(body_, picker_, opacity_);
            return std::ranges::any_of(layout.viewers, [&](const Rect& v) { return point.x >= v.x && point.x < v.x + v.width && point.y >= v.y && point.y < v.y + v.height; });
        };
        content.released = [this] {
            if (hosting_) hosting_->ReleaseLayers();
            hosting_.reset();
            menus_.Release();
            chrome_.Release(), icons_layer_.Release();
            fonts_ = false;
        };
        return content;
    }

private:
    // A colour from an owner: the panel shows it (its hue and saturation kept for a grey, as the wheel keeps its marker).
    void Take(Color color) {
        C::ColorPanelValue next = value_;
        const C::ColorHSB hsb = C::HSBOfColor(color);
        next.hsb.brightness = hsb.brightness;
        if (hsb.saturation > 0.0 && hsb.brightness > 0.0) next.hsb.hue = hsb.hue;
        if (hsb.brightness > 0.0) next.hsb.saturation = hsb.saturation;
        next.alpha = opacity_ ? color.a : 1.0;
        value_ = next;
        Renew();
    }

    // The controls are made again over the value at the next frame.
    void Renew() {
        if (hosting_) hosting_->ReleaseLayers();
        hosting_.reset();
    }

    C::HostingView& Hosting(double scale) {
        if (!hosting_ || pointerScale_ != scale) {
            std::string error;
            if (const Asset::Catalog* appKit = Asset::SharedCatalog(Asset::AppKitCatalog(resources_), &error))
            {
                pointer_ = std::make_shared<const Image>(Asset::FacetImage(*appKit, "NSColorPickerPointer", 0, scale == 1.0 ? 1 : 2, &error));
                spectrum_ = std::make_shared<const Image>(Asset::FacetImage(*appKit, "NSSpectrumUserImage", 0, scale == 1.0 ? 1 : 2, &error));
            }
            if (!error.empty()) std::fprintf(stderr, "Colors: %s\n", error.c_str());
            pointerScale_ = scale;
            // The list "Crayons" and each pencil's picture (NSColorPanelPencil<Name>, its key capitalized with the spaces taken out); only a
            // list of 48 is taken (_colorList).
            if (!pencils_) {
                auto made = std::make_shared<std::vector<C::ColorPencil>>();
                if (const std::optional<Asset::ColorList> list = Asset::ReadColorList(Asset::SystemColorLists(resources_) / "Crayons.clr", &error);
                    list && list->colors.size() == 48) {
                    const Asset::Catalog* appKit = Asset::SharedCatalog(Asset::AppKitCatalog(resources_), &error);
                    for (const Asset::NamedColor& c : list->colors) {
                        std::string art = "NSColorPanelPencil";
                        bool up = true;
                        for (char ch : c.name) {
                            if (ch == ' ') {
                                up = true;
                                continue;
                            }
                            art += up ? static_cast<char>(std::toupper(static_cast<unsigned char>(ch))) : static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                            up = false;
                        }
                        C::ColorPencil pencil{c.name, c.color.value_or(Color{}), nullptr};
                        if (appKit) pencil.art = std::make_shared<const Image>(Asset::FacetImage(*appKit, art, 0, 1, &error));
                        made->push_back(std::move(pencil));
                    }
                }
                pencils_ = std::move(made);
            }
            if (!palettes_) {
                palettes_ = std::make_shared<const std::vector<C::ColorPalette>>(ReadPalettes(resources_));
                paletteLight_ = PaletteLook(Asset::SharedCatalog(Asset::AquaCatalog(resources_), &error), Appearance::Light);
                paletteDark_ = PaletteLook(Asset::SharedCatalog(Asset::DarkAquaCatalog(resources_), &error), Appearance::Dark);
                const std::string saved = SavedPaletteName();
                for (std::size_t i = 0; i < palettes_->size(); ++i)
                    if ((*palettes_)[i].name == saved) paletteState_->list = static_cast<int>(i);
            }
            C::ColorPanelView view;
            view.palettes = palettes_, view.paletteLight = paletteLight_, view.paletteDark = paletteDark_, view.paletteState = paletteState_;
            // saveDefaults: "%ld%@" with 1 and the list's name.
            view.paletteListChosen = [](const std::string& name) {
                Asset::Value value;
                value.kind = Asset::Value::Kind::String, value.text = "1" + name;
                std::string ignored;
                Prefs::SetValue(kColorsDomain, "NSColorPickerPageableNameListDefaults", value, &ignored);
            };
            view.value = value_, view.pointer = pointer_, view.picker = picker_, view.opacity = opacity_, view.pencils = pencils_;
            view.spectrum = spectrum_, view.imagePoint = imagePoint_;
            view.slidersMode = slidersMode_, view.entryMode = entryMode_;
            view.slidersModeChosen = [this](C::ColorSlidersMode mode) {
                slidersMode_ = mode;
                SaveString("NSColorPickerSlidersDefaults", static_cast<long>(mode));
                SaveString("NSColorPanelMode", static_cast<long>(mode));
            };
            view.entryModeChosen = [this](C::ColorEntryMode mode) {
                entryMode_ = mode;
                Asset::Value value;
                value.kind = Asset::Value::Kind::Integer, value.integer = static_cast<int>(mode);
                std::string ignored;
                Prefs::SetValue(kColorsDomain, "NSColorPickerPreferredRGBEntryMode", value, &ignored);
            };
            view.changed = [this](C::ColorPanelValue next, bool) {
                value_ = next;
                shared_->owners.Tell(C::ColorOfPanel(next));
            };
            if (hosting_) hosting_->ReleaseLayers();
            hosting_ = std::make_unique<C::HostingView>(Runtime::Element(view));
        }
        return *hosting_;
    }

    bool Layers(Platform::WindowRenderer& renderer, Render::Layer& parent, Size body, double scale, Appearance appearance, std::string* error) {
        {
            std::lock_guard<std::mutex> lock(shared_->mutex);
            if (shared_->pending) Take(*shared_->pending), shared_->pending.reset();
        }
        const std::filesystem::path font = Asset::SystemFont(resources_);
        if (!measure_) {
            measure_ = C::MakeSystemLabelMeasure(font, error, resources_);
            if (!measure_) return false;
        }
        if (!fonts_) {
            if (!chrome_.SetFonts(renderer.Context(), font, resources_, error)) return false;
            if (!icons_layer_.SetFonts(renderer.Context(), font, resources_, error)) return false;
            fonts_ = true;
        }
        if (icons_scale_ != scale) {
            const Asset::Catalog* catalog = Asset::SharedCatalog(Asset::SystemAppearanceCatalog(resources_), error);
            if (catalog == nullptr) {
                if (error->empty()) *error = "SystemAppearance's Assets.car was not read";
                return false;
            }
            for (std::size_t i = 0; i < C::ColorPanelPickerCount; ++i) {
                // NSImage asks in the user interface's direction: CoreUI's 5, left to right.
                Image image = Asset::FacetImage(*catalog, C::ColorPanelPickerImage(static_cast<C::ColorPanelPicker>(i)), 0, scale == 1.0 ? 1 : 2, error, 5);
                if (image.width == 0) {
                    if (error->empty()) *error = std::string("the colour panel's image ") + C::ColorPanelPickerImage(static_cast<C::ColorPanelPicker>(i)) + " is empty";
                    return false;
                }
                icons_[i] = std::make_shared<const Image>(std::move(image));
            }
            icons_scale_ = scale;
        }
        C::HostingView& hosting = Hosting(scale);
        if (!hosting.PrepareLayers(renderer.Context(), font, resources_, error)) return false;
        const double now = Now();
        if (!menus_.Prepare(renderer.Context(), font, resources_, error)) return false;
        // A menu a control asked for, taken before the next layout makes the leaves again.
        std::optional<C::MenuRequest> asked = hosting.TakeMenu();
        hosting.Layout(body, {appearance, active_, scale, measure_, App::SystemClipboard()});
        hosting.UpdateLayers(renderer.Layers(), body, scale, now);

        body_ = body;
        const C::ColorPanelLayout layout = C::ColorPanelLayoutOf(body, picker_, opacity_);
        std::vector<C::ControlOverlay> parts;
        std::vector<C::ControlGlass> glasses;
        glasses.push_back({C::ColorPanelPlatterGlass(layout.platters[static_cast<std::size_t>(picker_)], appearance, scale), std::nullopt, {}});
        for (std::size_t i = 0; i < C::ColorPanelPickerCount; ++i) {
            C::ControlOverlay icon;
            icon.frame = layout.icons[i], icon.picture = icons_[i];
            icon.pictureKey = std::string(C::ColorPanelPickerImage(static_cast<C::ColorPanelPicker>(i))) + std::to_string(scale);
            parts.push_back(std::move(icon));
        }
        C::AppendColorPanelDivider(layout.divider, appearance, parts);
        C::AppendColorPanelWell(layout.well, C::ColorOfPanel(value_), appearance, scale, parts);
        C::AppendColorPanelMagnifier(layout.magnifier, magnifierPressed_, active_, appearance, parts);
        C::AppendColorPanelSwatches(layout.swatches, {}, appearance, parts);
        // The glass first, under the items it holds.
        chrome_.Update(renderer.Layers(), {}, glasses, body, scale);
        icons_layer_.Update(renderer.Layers(), parts, {}, body, scale);
        C::SetLayerFrame(chrome_.Root(), {0.0, 0.0, body.width, body.height});
        C::SetLayerFrame(icons_layer_.Root(), {0.0, 0.0, body.width, body.height});
        if (asked) menus_.Show(std::move(*asked), *measure_, {0.0, 0.0, body.width, body.height}, appearance, scale, now);
        menus_.Step(now);
        menus_.Update(renderer.Layers(), body, scale);
        Render::Layer* const order[] = {&chrome_.Root(), &icons_layer_.Root(), &hosting.Root(), &menus_.Root()};
        C::ArrangeSublayers(parent, order);
        return true;
    }

    bool Pointer(const Platform::PointerEvent& event) {
        if (Platform::OtherButton(event)) return false;
        const Runtime::PointerPhase phase = Platform::PhaseOf(event.type);
        // An open menu takes every event (NSPopUpButtonCell's tracking).
        if (menus_.Open()) {
            menus_.OnPointer(phase, event.position, Now());
            return true;
        }
        // A press on a toolbar item selects its picker (the toolbar's selectable items).
        if (phase == Runtime::PointerPhase::Down) {
            const C::ColorPanelLayout layout = C::ColorPanelLayoutOf(body_, picker_, opacity_);
            for (std::size_t i = 0; i < C::ColorPanelPickerCount; ++i) {
                const Rect& v = layout.viewers[i];
                if (event.position.x >= v.x && event.position.x < v.x + v.width && event.position.y >= v.y && event.position.y < v.y + v.height) {
                    Switch(static_cast<C::ColorPanelPicker>(i));
                    return true;
                }
            }
        }
        // The magnifier highlights while pressed and goes back up (its action, the system's loupe, is outside the panel).
        const Rect m = C::ColorPanelLayoutOf(body_).magnifier;
        const bool inside = event.position.x >= m.x && event.position.x < m.x + m.width && event.position.y >= m.y && event.position.y < m.y + m.height;
        if (phase == Runtime::PointerPhase::Down && inside) return magnifierPressed_ = true;
        if (magnifierPressed_ && phase != Runtime::PointerPhase::Move) {
            magnifierPressed_ = false;
            return true;
        }
        return hosting_ && hosting_->OnPointer(phase, event.position, event.clicks, event.modifiers);
    }

    void Scroll(const Platform::ScrollEvent& event) {
        if (menus_.Open()) menus_.OnWheel(event.position, event.lines, Now());
        else if (hosting_) hosting_->OnScroll(event, Now());
    }

    // _switchToPicker:: the new picker's view in the old one's place, the mode saved (the sliders picker's own sub-mode for it), and the window's
    // frame changed by the difference of the top stack's fitting heights (_resizeWindowForTopStackViewHeightChange:), its top kept.
    //@re D AppKit -[NSColorPanel _switchToPicker:]
    void Switch(C::ColorPanelPicker picker) {
        if (picker == picker_) return;
        const auto height = [](C::ColorPanelPicker p) { return C::ColorPanelPickerTopInset(p) + C::ColorPanelPickerHeight(p); };
        const double delta = height(picker) - height(picker_);
        picker_ = picker;
        long mode = 6;
        switch (picker) {
        case C::ColorPanelPicker::Wheel: mode = 6; break;
        case C::ColorPanelPicker::Sliders: mode = static_cast<long>(slidersMode_); break;
        case C::ColorPanelPicker::Palettes: mode = 5; break;
        case C::ColorPanelPicker::Image: mode = 4; break;
        case C::ColorPanelPicker::Pencils: mode = 7; break;
        }
        SaveString("NSColorPanelMode", mode);
        Renew();
        if (delta != 0.0 && resize_) resize_({body_.width, body_.height + delta});
    }

    std::filesystem::path resources_;
    std::shared_ptr<ColorPanelWindow::Shared> shared_;
    std::function<void(Size)> resize_;
    std::shared_ptr<const std::vector<C::ColorPencil>> pencils_;
    std::shared_ptr<const Image> spectrum_;
    std::shared_ptr<std::optional<Point>> imagePoint_ = std::make_shared<std::optional<Point>>();
    std::shared_ptr<const std::vector<C::ColorPalette>> palettes_;
    std::shared_ptr<const C::ColorPaletteLook> paletteLight_, paletteDark_;
    std::shared_ptr<C::ColorPalettesState> paletteState_ = std::make_shared<C::ColorPalettesState>();
    C::MenuOverlay menus_;
    C::ColorSlidersMode slidersMode_ = C::ColorSlidersMode::Gray;
    C::ColorEntryMode entryMode_ = C::ColorEntryMode::Byte;
    C::ColorPanelValue value_;
    C::ColorPanelPicker picker_ = C::ColorPanelPicker::Wheel;
    std::unique_ptr<C::HostingView> hosting_;
    std::shared_ptr<const Image> pointer_;
    double pointerScale_ = 0.0;
    std::array<std::shared_ptr<const Image>, C::ColorPanelPickerCount> icons_;
    double icons_scale_ = 0.0;
    std::shared_ptr<const C::LabelMeasure> measure_;
    C::ControlLayers chrome_, icons_layer_;
    bool fonts_ = false, active_ = true, magnifierPressed_ = false, opacity_ = true;
    Size body_ = C::ColorPanelBody();
};

} // namespace

std::uint64_t ColorPanelWindow::Activate(Color color, C::ColorPanelOwner owner, bool alone, std::optional<Appearance> appearance) {
    const bool front = owner.front;
    const std::uint64_t id = shared_->owners.Add(std::move(owner), alone);
    {
        const std::lock_guard<std::mutex> lock(shared_->mutex);
        shared_->pending = color;
    }
    if (!front && !open_.load()) return id;
    if (open_.exchange(true)) {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (host_ != nullptr) host_->Perform([shared = shared_, host = host_, front] {
            shared->followOwners();
            if (front) host->Show();   // orderFrontColorPanel:
        });
        return id;
    }
    if (thread_.joinable()) thread_.join();
    std::optional<Appearance> theme = theme_;
    if (!theme && appearance && *appearance != SystemAppearance()) theme = appearance;
    thread_ = std::thread([this, color, theme, shared = shared_] {
        auto surface = std::make_shared<ColorPanelSurface>(resources_, shared, color, [this](Size body) {
            std::lock_guard<std::mutex> lock(mutex_);
            if (host_ != nullptr) host_->ResizeBody(body);
        });
        shared->followOwners = [surface = surface.get()] { surface->FollowOwners(); };
        WindowOptions options;
        options.body = C::ColorPanelBody(surface->Picker(), surface->Opacity());
        options.toolbar = C::ColorPanelTitlebar();
        options.title = "Colors"_localized;
        options.theme = theme;
        options.minimizable = false;
        options.pictureContent = false;
        options.hosted = [this](Platform::WindowHost* host) {
            std::lock_guard<std::mutex> lock(mutex_);
            host_ = host;
        };
        std::string error;
        if (RunWindow(resources_, options, surface->Content(), &error) != 0) ReportFailure("Colors", error);
        open_ = false;
        shared->owners.ResignAll();
    });
    return id;
}

void ColorPanelWindow::Show(std::uint64_t owner, Color color) {
    if (!shared_->owners.Has(owner)) return;
    {
        const std::lock_guard<std::mutex> lock(shared_->mutex);
        shared_->pending = color;
    }
    const std::lock_guard<std::mutex> lock(mutex_);
    if (host_ != nullptr) host_->RequestFrame();
}

void ColorPanelWindow::Resign(std::uint64_t owner) {
    shared_->owners.Remove(owner);
    const std::lock_guard<std::mutex> lock(mutex_);
    if (host_ != nullptr) host_->Perform([shared = shared_] { shared->followOwners(); });
}

void ColorPanelWindow::Open(Color color, std::function<void(Color)> changed, std::function<void()> closed) {
    Activate(color, {.changed = std::move(changed), .resigned = std::move(closed)}, true);
}

void ColorPanelWindow::Close() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (host_ != nullptr) host_->Close();
    }
    if (thread_.joinable()) thread_.join();
}

ColorPanelPicture ColorPanelWithoutWindow(const std::filesystem::path& resources, Color color) {
    const auto surface = std::make_shared<ColorPanelSurface>(resources, std::make_shared<ColorPanelWindow::Shared>(), color, nullptr);
    WindowContent content = surface->Content();
    // The content's closures hold the surface by its address: this one keeps it.
    content.moving = [surface, moving = std::move(content.moving)] { return moving(); };
    return {std::move(content), C::ColorPanelBody(surface->Picker())};
}

ColorPanelWindow::ColorPanelWindow(std::filesystem::path resources) : resources_(std::move(resources)), shared_(std::make_shared<Shared>()) {}

ColorPanelWindow& SharedColorPanel(const std::filesystem::path& resources) {
    static ColorPanelWindow panel(resources);
    return panel;
}

} // namespace Glassier::App

namespace Glassier::Components {

std::uint64_t ActivateColorPanel(Color color, ColorPanelOwner owner, bool alone, std::optional<Appearance> appearance) {
    return App::SharedColorPanel(App::FindAssets()).Activate(color, std::move(owner), alone, appearance);
}

void ShowInColorPanel(std::uint64_t owner, Color color) { App::SharedColorPanel(App::FindAssets()).Show(owner, color); }

void ResignColorPanel(std::uint64_t owner) { App::SharedColorPanel(App::FindAssets()).Resign(owner); }

} // namespace Glassier::Components
