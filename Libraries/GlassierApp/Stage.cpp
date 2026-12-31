#include <GlassierApp/Stage.h>

#include <Glassier/Platform/Preferences.h>

#include <cstdio>

namespace Glassier::App {

namespace {

namespace Prefs = Platform::Preferences;

// The appearance keys of the global domain, as SkyLight writes them (set_appearance_theme_cf_pref 0x182a256f4,
// _SLSSetAppearanceThemeSwitchesAutomatically 0x182a25914: kCFPreferencesAnyApplication, current user, any host), and the backdrop's
// of Glassier's domain.
constexpr const char* kInterfaceStyle = "AppleInterfaceStyle";
constexpr const char* kSwitchesAutomatically = "AppleInterfaceStyleSwitchesAutomatically";
constexpr const char* kBackdrop = "Backdrop";
constexpr const char* kColour = "Colour";
constexpr const char* kPhotograph = "Photograph";
constexpr const char* kFile = "File";
constexpr const char* kPlacement = "Placement";
constexpr const char* kFill = "FillColour";
constexpr const char* kGradient = "ShouldGenerateGradient";
constexpr const char* kBlueprintPaper = "BlueprintPaper";
constexpr const char* kBlueprintLines = "BlueprintLines";
constexpr const char* kBlueprintDarkPaper = "BlueprintDarkPaper";
constexpr const char* kBlueprintDarkLines = "BlueprintDarkLines";
constexpr const char* kBlueprintSpacing = "BlueprintSpacing";
constexpr const char* kBackdropNames[] = {"Photograph", "Colour", "Grid", "Blueprint"};

//@own: a string value
Asset::Value Text(std::string text) {
    Asset::Value value;
    value.kind = Asset::Value::Kind::String, value.text = std::move(text);
    return value;
}

//@own: a boolean value
Asset::Value Boolean(bool on) {
    Asset::Value value;
    value.kind = Asset::Value::Kind::Boolean, value.boolean = on;
    return value;
}

//@own: a real value
Asset::Value Real(double number) {
    Asset::Value value;
    value.kind = Asset::Value::Kind::Real, value.real = number;
    return value;
}

//@own: a number of a value that holds one (a real, an integer), else `fallback`
double Number(const Asset::Value& value, double fallback) {
    if (value.kind == Asset::Value::Kind::Real) return value.real;
    if (value.kind == Asset::Value::Kind::Integer) return static_cast<double>(value.integer);
    return fallback;
}

//@own: a colour as four reals, r g b a
Asset::Value ColourValue(const Color& c) {
    Asset::Value colour;
    colour.kind = Asset::Value::Kind::Array;
    for (const float part : {c.r, c.g, c.b, c.a}) {
        Asset::Value number;
        number.kind = Asset::Value::Kind::Real, number.real = part;
        colour.items.push_back(number);
    }
    return colour;
}

//@own: a colour of four reals in Glassier's domain under `key`, `colour` kept when there is none
void ReadColour(const char* key, Color& colour) {
    const std::optional<Asset::Value> value = Prefs::CopyValue(kStageDomain, key);
    if (!value || value->kind != Asset::Value::Kind::Array || value->items.size() != 4) return;
    float* parts[4] = {&colour.r, &colour.g, &colour.b, &colour.a};
    for (std::size_t i = 0; i < 4; ++i) *parts[i] = static_cast<float>(Number(value->items[i], *parts[i]));
}

} // namespace

//@own: the appearance from the global domain, the backdrop's kind, photograph, file and colour from Glassier's
StageChoices SavedStageChoices() {
    StageChoices choices;
    const std::optional<Appearance> appearance = SavedAppearance();
    choices.appearance = !appearance ? AppearanceChoice::System : *appearance == Appearance::Dark ? AppearanceChoice::Dark : AppearanceChoice::Light;
    if (const std::optional<Asset::Value> kind = Prefs::CopyValue(kStageDomain, kBackdrop); kind && kind->kind == Asset::Value::Kind::String)
        for (std::size_t i = 0; i < std::size(kBackdropNames); ++i)
            if (kind->text == kBackdropNames[i]) choices.backdrop = static_cast<BackdropKind>(i);
    if (const std::optional<Asset::Value> name = Prefs::CopyValue(kStageDomain, kPhotograph); name && name->kind == Asset::Value::Kind::String)
        choices.photograph = name->text;
    if (const std::optional<Asset::Value> file = Prefs::CopyValue(kStageDomain, kFile); file && file->kind == Asset::Value::Kind::String)
        choices.file = file->text;
    if (const std::optional<Asset::Value> placement = Prefs::CopyValue(kStageDomain, kPlacement); placement && placement->kind == Asset::Value::Kind::Integer &&
                                                                                                   placement->integer >= 1 && placement->integer <= 5)
        choices.placement = static_cast<PhotoPlacement>(placement->integer);
    ReadColour(kColour, choices.colour);
    ReadColour(kFill, choices.fill);
    if (const std::optional<Asset::Value> gradient = Prefs::CopyValue(kStageDomain, kGradient); gradient && gradient->kind == Asset::Value::Kind::Boolean)
        choices.gradient = gradient->boolean;
    ReadColour(kBlueprintPaper, choices.blueprint.paper);
    ReadColour(kBlueprintLines, choices.blueprint.lines);
    ReadColour(kBlueprintDarkPaper, choices.blueprintDark.paper);
    ReadColour(kBlueprintDarkLines, choices.blueprintDark.lines);
    if (const std::optional<Asset::Value> spacing = Prefs::CopyValue(kStageDomain, kBlueprintSpacing))
        if (const double value = Number(*spacing, 0.0); value >= 4.0 && value <= 200.0) choices.blueprint.spacing = choices.blueprintDark.spacing = value;
    return choices;
}

//@re D AppearancePreferencesFramework AppearanceThemeModel.change(to:)
bool SaveStageChoices(const StageChoices& choices, std::string* error) {
    // AppearanceThemeModel.change(to:) (0x2612ce148): SwitchesAutomatically true for Automatic, removed otherwise; Light or Dark then
    // sets the theme, its style "Dark" or removed; Automatic leaves the style as it was.
    std::vector<std::pair<std::string, std::optional<Asset::Value>>> global;
    global.emplace_back(kSwitchesAutomatically, choices.appearance == AppearanceChoice::System ? std::optional(Boolean(true)) : std::nullopt);
    if (choices.appearance != AppearanceChoice::System)
        global.emplace_back(kInterfaceStyle, choices.appearance == AppearanceChoice::Dark ? std::optional(Text("Dark")) : std::nullopt);
    if (!Prefs::SetValues(Prefs::kGlobalDomain, global, error)) return false;
    Asset::Value placementValue;
    placementValue.kind = Asset::Value::Kind::Integer, placementValue.integer = static_cast<int>(choices.placement);
    return Prefs::SetValues(kStageDomain,
                            {{kBackdrop, Text(kBackdropNames[static_cast<std::size_t>(choices.backdrop)])},
                             {kPhotograph, Text(choices.photograph)},
                             {kFile, choices.file.empty() ? std::nullopt : std::optional(Text(choices.file))},
                             {kPlacement, placementValue},
                             {kColour, ColourValue(choices.colour)},
                             {kFill, ColourValue(choices.fill)},
                             {kGradient, Boolean(choices.gradient)},
                             {kBlueprintPaper, ColourValue(choices.blueprint.paper)},
                             {kBlueprintLines, ColourValue(choices.blueprint.lines)},
                             {kBlueprintDarkPaper, ColourValue(choices.blueprintDark.paper)},
                             {kBlueprintDarkLines, ColourValue(choices.blueprintDark.lines)},
                             {kBlueprintSpacing, Real(choices.blueprint.spacing)}},
                            error);
}

//@own: the defaults' watcher dropped with the stage
Stage::~Stage() {
    if (savedWatch_) Prefs::Unwatch(*savedWatch_);
}

// A write of something else in the defaults leaves what this run chose for itself as it is.
//@own: the saved choices now, and after each write to the defaults that changes them
void Stage::FollowSaved() {
    const StageChoices saved = SavedStageChoices();
    Set(saved);
    if (!savedWatch_) savedWatch_ = Prefs::Watch([this, last = saved]() mutable {
        const StageChoices now = SavedStageChoices();
        if (now != last) last = now, Set(now);
    });
}

//@own: set, then written; a write that fails is told on the error stream and the choice holds for this run
void Stage::Choose(const StageChoices& choices) {
    Set(choices);
    std::string error;
    if (!SaveStageChoices(choices, &error)) std::fprintf(stderr, "Stage: %s\n", error.c_str());
}

namespace {

// The backdrop as a window draws it.
class StageUnder final : public WindowBackdrop {
public:
    //@own: see UseStage
    StageUnder(std::shared_ptr<Stage> stage, std::function<void(const StageBackdrop::Measured&)> told) : stage_(std::move(stage)), told_(std::move(told)) { backdrop_.Measure(static_cast<bool>(told_)); }
    //@own: the stage's choice of now
    bool Update(Render::Context& context, const std::filesystem::path& resources, Size body, double scale, Appearance appearance, std::string* error) override {
        const StageChoices choices = stage_->Choices();
        if (!backdrop_.Update(context, resources, choices, body, scale, appearance, error)) return false;
        if (told_) told_(backdrop_.Under(choices, body));
        return true;
    }
    //@own: see the base
    Render::Layer& Root() override { return backdrop_.Root(); }
    //@own: see the base
    void Release() override { backdrop_.Release(); }

private:
    std::shared_ptr<Stage> stage_;
    std::function<void(const StageBackdrop::Measured&)> told_;
    StageBackdrop backdrop_;
};

} // namespace

//@own: see the header
void UseStage(WindowOptions& options, std::shared_ptr<Stage> stage, std::function<void(const StageBackdrop::Measured&)> under) {
    options.backdrop = std::make_shared<StageUnder>(stage, std::move(under));
    options.follows = std::move(stage);
}

} // namespace Glassier::App
