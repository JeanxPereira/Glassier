#pragma once

// The stage a program's window shows its content on: what a person chose in the settings window (the backdrop, the appearance), shared by
// the window and the settings window, which run on threads of their own; and the backdrop's layers.
#include <GlassierApp/Photograph.h>
#include <GlassierApp/Theme.h>
#include <GlassierApp/Window.h>

#include <Glassier/Components/BlueprintGrid.h>
#include <Glassier/Components/CanvasDotGridLayers.h>
#include <Glassier/Components/LayerParts.h>
#include <GlassierApp/WallpaperGradient.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Types.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Glassier::App {

// What lies behind the content: a photograph (one the system has, by name, or a file of the person's), one colour, Freeform's canvas
// with its dot grid, or Glassier's own blueprint paper.
enum class BackdropKind : std::uint8_t { Photograph, Colour, Grid, Blueprint };

struct StageChoices {
    BackdropKind backdrop = BackdropKind::Photograph;
    // The photograph: one of StagePhotoNames, or "file" for the person's own, `file` (UTF-8), kept while another is shown as the
    // pane's Your Photos keeps what was added.
    std::string photograph = "rainbow";
    std::string file;
    PhotoPlacement placement = PhotoPlacement::Crop;
    // The colour around a picture that leaves part of the screen (Fit to Screen, Center): the Image provider's Color option, by default
    // systemDesktopBackground.
    Color fill = kDesktopBackground;
    Color colour{0.0f, 0.0f, 0.0f, 1.0f};
    // The Colors item's Gradient switch (shouldGenerateGradient), off by default.
    bool gradient = false;
    AppearanceChoice appearance = AppearanceChoice::System;
    // The blueprint's paper, lines and spacing, in the light appearance and in the dark one.
    Components::BlueprintStyle blueprint = Components::LightBlueprint(), blueprintDark = Components::DarkBlueprint();
    Components::BlueprintStyle& BlueprintFor(bool dark) { return dark ? blueprintDark : blueprint; }
    const Components::BlueprintStyle& BlueprintFor(bool dark) const { return dark ? blueprintDark : blueprint; }
    bool operator==(const StageChoices& other) const {
        return backdrop == other.backdrop && appearance == other.appearance && photograph == other.photograph && file == other.file && placement == other.placement &&
               Same(colour, other.colour) && Same(fill, other.fill) && gradient == other.gradient && blueprint == other.blueprint &&
               blueprintDark == other.blueprintDark;
    }
    static bool Same(const Color& a, const Color& b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
    }
};

// The choices as the user's defaults hold them: the appearance in the global domain as macOS keeps it (AppleInterfaceStyle "Dark",
// AppleInterfaceStyleSwitchesAutomatically), the backdrop in Glassier's own domain (kStageDomain), each absent key its default.
inline constexpr std::string_view kStageDomain = "com.glassier.stage";
StageChoices SavedStageChoices();
// The choices written to the defaults; false and *error when they cannot be.
bool SaveStageChoices(const StageChoices& choices, std::string* error);
// The choices behind a lock; whoever watches them is called after each change, on the thread that made it.
class Stage : public Theme {
public:
    ~Stage() override;

    // The saved choices taken now and again after every write to the defaults (another program's included); a choice set later for
    // one run (a --dark argument) holds until the next write.
    void FollowSaved();
    // A person's choice: set, and written to the defaults.
    void Choose(const StageChoices& choices);

    StageChoices Choices() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return choices_;
    }
    void Set(const StageChoices& choices) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (choices_ == choices) return;
            choices_ = choices;
        }
        Tell();
    }
    AppearanceChoice Chosen() const override { return Choices().appearance; }

private:
    mutable std::mutex mutex_;
    StageChoices choices_;
    std::optional<std::size_t> savedWatch_;
};

// The backdrop's layers, under the content.
class StageBackdrop {
public:
    //@own: the photograph from `appleDir`, the canvas made on the same context; false and *error on a failure
    bool Update(Render::Context& context, const std::filesystem::path& appleDir, const StageChoices& choices, Size body, double scale,
                Appearance appearance, std::string* error) {
        Render::Layer* shown = nullptr;
        switch (choices.backdrop) {
        case BackdropKind::Photograph:
            if (!photo_.Prepare(context, appleDir, {choices.photograph, choices.photograph == kStagePhotoFile ? choices.file : std::string()}, error)) return false;
            photo_.Place(body, scale, choices.placement);
            // The layer's background under a picture that leaves part of it: the Color option.
            Components::SetLayerFrame(matte_, {0.0, 0.0, body.width, body.height});
            matte_.SetBackgroundColor(choices.fill.r * choices.fill.a, choices.fill.g * choices.fill.a, choices.fill.b * choices.fill.a, choices.fill.a);
            {
                Render::Layer* const both[] = {&matte_, &photo_.Root()};
                Components::ArrangeSublayers(root_, both);
            }
            Components::SetLayerFrame(root_, {0.0, 0.0, body.width, body.height});
            return true;
        case BackdropKind::Colour:
            // GradientWallpaper's CAGradientLayer (WallpaperGradientExtension sub_10000828C): white behind, the two colours stretched over it.
            if (!gradientContents_) gradientContents_ = Render::Contents::Create(context);
            if (!gradientTexture_ || !StageChoices::Same(gradientOf_, choices.colour) || gradientOn_ != choices.gradient || (measured_ && !gradientLuma_)) {
                const Image image = Components::WallpaperGradientImage(choices.colour, choices.gradient);
                gradientTexture_ = gradientContents_->Set(image, error);
                if (gradientTexture_ == nullptr) return false;
                colour_.SetContents(gradientTexture_, image.width, image.height);
                gradientLuma_ = measured_ ? std::make_shared<const Components::LumaPlane>(Components::LumaOf(image)) : nullptr;
                gradientOf_ = choices.colour, gradientOn_ = choices.gradient;
            }
            Components::SetLayerFrame(colour_, {0.0, 0.0, body.width, body.height});
            colour_.SetBackgroundColor(1.0f, 1.0f, 1.0f, 1.0f);
            shown = &colour_;
            break;
        case BackdropKind::Grid:
            if (!grid_) grid_ = std::make_unique<Components::CanvasDotGridLayers>(context);
            if (!grid_->Update(body, scale, appearance == Appearance::Dark, error)) return false;
            shown = &grid_->Root();
            break;
        case BackdropKind::Blueprint:
            if (!blueprint_) blueprint_ = std::make_unique<Components::BlueprintGridLayers>(context);
            if (!blueprint_->Update(body, scale, choices.BlueprintFor(appearance == Appearance::Dark), error)) return false;
            shown = &blueprint_->Root();
            break;
        }
        Render::Layer* const order[] = {shown};
        Components::ArrangeSublayers(root_, order);
        Components::SetLayerFrame(root_, {0.0, 0.0, body.width, body.height});
        return true;
    }
    //@own: what was made on the renderer's context goes
    void Release() {
        Components::ArrangeSublayers(root_, {});
        photo_.Release(), grid_.reset(), blueprint_.reset();
        colour_.SetContents(nullptr, 0, 0), gradientContents_.reset(), gradientTexture_ = nullptr, gradientLuma_.reset();
    }
    // A picture's luma and where the whole picture lies in the body.
    struct Measured {
        std::shared_ptr<const Components::LumaPlane> luma;
        Rect frame{};
    };
    // Whether the photograph's or the gradient's luma is kept; set before the first Update.
    void Measure(bool measured) { measured_ = measured, photo_.Measure(measured); }
    // What lies under the content when it is a picture (the photograph, the colour's gradient), else none.
    Measured Under(const StageChoices& choices, Size body) const {
        if (choices.backdrop == BackdropKind::Photograph && photo_.Luma()) return {photo_.Luma(), photo_.Frame()};
        if (choices.backdrop == BackdropKind::Colour && gradientLuma_) return {gradientLuma_, {0.0, 0.0, body.width, body.height}};
        return {};
    }
    Render::Layer& Root() { return root_; }
    // The photograph when the backdrop shows one (what a surface may sample as behind it), else none.
    const Photograph* ShownPhoto(const StageChoices& choices) const { return choices.backdrop == BackdropKind::Photograph && photo_.Texture() != nullptr ? &photo_ : nullptr; }

private:
    Render::Layer root_, colour_, matte_;
    std::unique_ptr<Render::Contents> gradientContents_;
    Render::Texture* gradientTexture_ = nullptr;
    Color gradientOf_{};
    bool gradientOn_ = false, measured_ = false;
    std::shared_ptr<const Components::LumaPlane> gradientLuma_;
    Photograph photo_;
    std::unique_ptr<Components::CanvasDotGridLayers> grid_;
    std::unique_ptr<Components::BlueprintGridLayers> blueprint_;
};

// A window over the stage: its appearance is the stage's choice, and the stage's backdrop lies under the content. `under`, when given, is told
// before each frame's layers what picture lies there, which is then measured. A window that takes the choice alone sets WindowOptions::follows.
void UseStage(WindowOptions& options, std::shared_ptr<Stage> stage, std::function<void(const StageBackdrop::Measured&)> under = {});

} // namespace Glassier::App
