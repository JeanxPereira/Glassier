#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Paragraph.h>
#include <Glassier/Components/ToolTip.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace Glassier::Components {

namespace {

constexpr double kDelay = 1.5, kQuickDelay = 0.25, kQuick = 0.5;            // NSInitialToolTipDelay, and within how long of the last tip
constexpr double kFadeFrom = 1.5, kFadeStep = 0.1, kFadeInterval = 0.05;    // the alpha's counter and its timer

} // namespace

//@re D AppKit -[NSToolTipManager mouseEnteredToolTip:inWindow:pointInWindow:]
bool ToolTipSession::Over(std::optional<std::uint64_t> view, const std::string& text, Point pointer, double now) {
    pointer_ = pointer;
    if (view == view_) {
        text_ = text;
        return false;
    }
    view_ = view, text_ = text;
    due_.reset();
    if (!view) {
        if (shown_ && !fades_) fades_ = now;
        return shown_.has_value();
    }
    due_ = now + (shown_ ? 0.0 : left_ && now - *left_ < kQuick ? kQuickDelay : kDelay);
    return true;
}

//@re D AppKit -[NSToolTipManager abortToolTip]
void ToolTipSession::Abort(double now) {
    due_.reset();
    if (shown_) Gone(now);
}

//@own: off the screen
void ToolTipSession::Gone(double now) { shown_.reset(), fades_.reset(), left_ = now; }

//@re D AppKit -[NSToolTipManager displayToolTip:]
void ToolTipSession::Show() {
    due_.reset(), fades_.reset();
    shown_ = Shown{text_, pointer_, 1.0, ++serial_};
}

//@re D AppKit -[NSToolTipManager fadeToolTip:]
std::optional<double> ToolTipSession::Step(double now) {
    if (due_ && now >= *due_) Show();
    if (due_) return due_;
    if (!fades_) return std::nullopt;
    const double steps = std::floor((now - *fades_) / kFadeInterval + 1.0e-6), counter = kFadeFrom - steps * kFadeStep;
    if (counter <= 1.0e-6) {
        Gone(now);
        return std::nullopt;
    }
    shown_->opacity = std::min(counter, 1.0);
    return *fades_ + (steps + 1.0) * kFadeInterval;
}

//@re D AppKit -[NSToolTipStringDrawingLayoutManager _sizeWithSize:attributedString:]
ToolTipText LayOutToolTip(const std::string& text, const LabelMeasure& measure, double scale) {
    constexpr double kLeast = 250.0, kMost = 500.0, kGolden = 1.618, kNear = 0.0809, kEnough = 4.0, kAround = 1.0;
    constexpr double kMarginX = 6.0, kMarginY = 2.0;
    std::vector<std::string> seams;
    ToolTipText out;
    out.lineHeight = measure.Measure("Ag", ToolTipPointSize, scale, seams).height;
    const auto widthOf = [&](const std::string& line) { return measure.Measure(line, ToolTipPointSize, scale, seams).width; };
    // The lines for a width, how wide the widest is, and the widest of the paragraphs' last lines.
    struct Laid {
        std::vector<std::string> lines;
        double wide = 0.0, last = 0.0;
    };
    const auto lay = [&](double width) {
        Laid laid;
        for (std::size_t from = 0; from <= text.size();) {
            const std::size_t end = std::min(text.find('\n', from), text.size());
            std::vector<std::string> lines = LimitedLines(measure, text.substr(from, end - from), ToolTipPointSize, false, scale, width, 0);
            if (lines.empty()) lines.emplace_back();
            for (const std::string& line : lines) laid.wide = std::max(laid.wide, widthOf(line));
            if (lines.size() > 1) laid.last = std::max(laid.last, widthOf(lines.back()));
            std::ranges::move(lines, std::back_inserter(laid.lines));
            from = end + 1;
        }
        return laid;
    };
    Laid laid = lay(std::numeric_limits<double>::infinity());
    if (laid.wide > kMost) {
        double low = kLeast, high = kMost, width = kLeast;
        for (;;) {
            laid = lay(width);
            const double ratio = laid.wide / (out.lineHeight * static_cast<double>(laid.lines.size()));
            if (high - low < kEnough || std::abs(ratio - kGolden) < kNear) break;
            (ratio < kGolden ? low : high) = width;
            width = (low + high) * 0.5;
        }
        if (laid.last > 0.0 && laid.last <= width / 3.0) laid = lay(std::min(width + laid.last, kMost));
    }
    out.size = {std::round(laid.wide + 2.0 * kMarginX), std::round(out.lineHeight * static_cast<double>(laid.lines.size()) + 2.0 * kAround + 2.0 * kMarginY)};
    out.lines = std::move(laid.lines);
    return out;
}

//@re D AppKit -[NSToolTipManager displayToolTip:]
Rect PlaceToolTip(Point pointer, Size size, const Rect& screen, bool rightToLeft) {
    constexpr double kOffset = 18.0;
    Rect frame{rightToLeft ? pointer.x - size.width : pointer.x, pointer.y + 1.0 + kOffset, size.width, size.height};
    frame.x = std::max(std::min(frame.x, screen.x + screen.width - size.width - 1.0), screen.x);
    if (frame.y + frame.height > screen.y + screen.height) frame.y = pointer.y - kOffset - size.height;
    return frame;
}

// Material 17: the sidebar's rendition, Aqua.car 7780 and DarkAqua.car 7750.
//@re D CoreUI CUICoreThemeRenderer::CreateOrUpdateVisualEffectLayer
MenuMaterialLook ToolTipMaterialLookOf(Appearance appearance) {
    if (appearance == Appearance::Dark) return {30.0, 2.4, {0.1569f, 0.1569f, 0.1569f, 0.8f}, 0.14};
    return {30.0, 2.2, {0.9647f, 0.9647f, 0.9647f, 0.84f}, 0.915, true};
}

//@own: the text's font over the context
bool ToolTipLayers::SetFonts(Render::Context& context, const std::filesystem::path& font, const std::filesystem::path& symbols, std::string* error) {
    context_ = &context;
    return text_.SetFonts(context, font, symbols, error);
}

//@own: what was made on the context, given back while it lives
void ToolTipLayers::Release() {
    ArrangeSublayers(root_, {});
    text_.Release(), shadow_.Release(), behind_.reset();
    context_ = nullptr;
}

//@re D AppKit -[NSToolTipManager _newToolTipWindow]
void ToolTipLayers::Update(Render::LayerContext& layers, const ToolTipText& text, const Rect& frame, Size parent, Appearance appearance, double scale, const Image* behind,
                           const std::string& behindKey, bool rightToLeft) {
    constexpr double kLeft = 6.0, kTop = 3.0;
    SetLayerFrame(root_, {0.0, 0.0, parent.width, parent.height});
    SetLayerFrame(window_, frame);
    if (window_.Fields().cornerRadius != ToolTipCornerRadius) window_.SetCornerRadius(ToolTipCornerRadius), window_.SetCornerCurve(1);
    if (window_.Fields().masksToBounds != (behind != nullptr)) window_.SetMasksToBounds(behind != nullptr);
    std::vector<Render::Layer*> inside;
    if (behind && context_) {
        if (!behind_) behind_ = std::make_unique<ContentsLayer>(*context_);
        behind_->Stretch(behindKey, *behind, {0.0, 0.0, frame.width, frame.height}, scale);
        inside.push_back(&behind_->Root());
    }
    material_.Update({0.0, 0.0, frame.width, frame.height}, ToolTipCornerRadius, true, appearance, ToolTipMaterialLookOf);
    material_.AppendTo(inside);
    std::vector<ControlOverlay> parts;
    for (std::size_t i = 0; i < text.lines.size(); ++i) {
        ControlOverlay line;
        line.frame = {kLeft, kTop + static_cast<double>(i) * text.lineHeight, frame.width - kLeft, text.lineHeight};
        line.text = text.lines[i], line.pointSize = ToolTipPointSize, line.color = HierarchicalColor(HierarchicalLevel::Primary, appearance);
        if (rightToLeft) MirrorPart(line, frame.width);
        if (!line.text.empty()) parts.push_back(std::move(line));
    }
    text_.Update(layers, parts, {}, {frame.width, frame.height}, scale);
    inside.push_back(&text_.Root());
    ArrangeSublayers(window_, inside);
    shadow_.Update(context_, frame, ToolTipCornerRadius, Material::ShadowType::ToolTip, appearance, parent, scale);
    std::vector<Render::Layer*> order{&window_};
    shadow_.AppendTo(order);
    ArrangeSublayers(root_, order);
}

} // namespace Glassier::Components
