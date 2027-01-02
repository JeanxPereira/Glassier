#include "HostedLeaf.h"
#include "Components/Phone/PhoneControl.h"

#include <Glassier/Components/TitlebarAccessory.h>
#include <Glassier/Components/ActionButton.h>
#include <Glassier/Components/Checkbox.h>
#include "Components/ColorPanel/ColorImagePicker.h"
#include <Glassier/Components/ColorPanel.h>
#include <Glassier/Components/ColorPencils.h>
#include <Glassier/Components/ColorSlider.h>
#include <Glassier/Components/ColorValueField.h>
#include <Glassier/Components/ColorWell.h>
#include <Glassier/Components/ColorWheel.h>
#include <Glassier/Components/ComboBox.h>
#include <Glassier/Components/ControlGroup.h>
#include <Glassier/Components/DatePicker.h>
#include <Glassier/Components/GlassEffect.h>
#include <Glassier/Components/GlassFlexGeometry.h>
#include <Glassier/Components/GraphicIconView.h>
#include <Glassier/Components/GroupedForm.h>
#include <Glassier/Components/PopUpButton.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/ProgressIndicator.h>
#include <Glassier/Components/PushButton.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/SegmentedControl.h>
#include <Glassier/Components/Stepper.h>
#include <Glassier/Components/TabView.h>
#include <Glassier/Components/TableView.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Components/TextField.h>
#include <Glassier/Components/Toolbar.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace Glassier::Components {

namespace {

// The part makers of these put the opacity around the leaf in what they make.
//@own: whether a leaf's parts have its opacity already
bool FadesItself(const Runtime::DrawItem& item) {
    return item.kind == PartKind || item.kind == TextKind || item.kind == TextBlockKind || item.kind == FormBoxKind || item.kind == FormDividerKind || item.kind == GlassBackgroundKind;
}

// An opacity is each leaf's own: views at a part of theirs show through one another.
//@re D SwiftUICore DisplayList.ViewUpdater.Model.merge
void Fade(Render::Layer& root, double opacity) {
    if (root.Fields().opacity != static_cast<std::uint8_t>(std::lround(std::clamp(opacity, 0.0, 1.0) * 255.0))) root.SetOpacity(static_cast<float>(opacity));
}

//@own: twice the middle of a rectangle, which a mirror there takes an x from
double Twice(const Rect& r) { return 2.0 * r.x + r.width; }

//@own: a mirrored leaf with what cuts it on the other side
Runtime::DrawItem Unmirrored(Runtime::DrawItem item) {
    const double twice = Twice(item.frame);
    if (item.clip) item.clip->frame.x = twice - item.clip->frame.x - item.clip->frame.width;
    if (item.viewport) item.viewport->x = twice - item.viewport->x - item.viewport->width;
    return item;
}

//@own: the flex and the glow of a button or of an interactive glass, null for what has none
GlassButtonMotion* MotionOf(const Runtime::DrawItem& item) {
    const auto& drawing = *static_cast<const GlassButtonDrawing*>(item.payload.get());
    if (drawing.effect) return drawing.effect->motion.get();
    if (drawing.platter) return drawing.motion.get();
    auto* const input = dynamic_cast<GlassButtonInput*>(item.input.get());
    return input ? &input->Motion() : nullptr;
}

// By item, the glasses whose content it is, the innermost last: glass effects, and the platter of a toolbar's group, whose buttons are not in it, as
// they are drawn with it.
//@own: the marks of a list's glasses matched
std::map<std::size_t, std::vector<std::size_t>> ContentsOf(Runtime::DrawSpan list) {
    std::map<std::size_t, std::vector<std::size_t>> inside;
    std::vector<std::pair<const void*, std::size_t>> open;
    const auto platter = [&](const std::shared_ptr<const int>& tag) -> std::optional<std::size_t> {
        for (std::size_t i = list.size(); i-- > 0;) {
            if (list[i].kind != GlassButtonKind || !list[i].payload) continue;
            const auto& drawing = *static_cast<const GlassButtonDrawing*>(list[i].payload.get());
            if (drawing.platter && drawing.toolbarGroup == tag) return i;
        }
        return std::nullopt;
    };
    for (std::size_t i = 0; i < list.size(); ++i) {
        const Runtime::DrawItem& item = list[i];
        if (item.kind == GlassEffectEndKind) {
            std::erase_if(open, [&](const auto& one) { return one.first == item.payload.get(); });
            continue;
        }
        if ((item.kind == ToolbarGroupBeginKind || item.kind == ToolbarGroupEndKind) && item.payload) {
            const std::shared_ptr<const int>& tag = static_cast<const ToolbarGroupDrawing*>(item.payload.get())->tag;
            if (item.kind == ToolbarGroupEndKind) std::erase_if(open, [&](const auto& one) { return one.first == tag.get(); });
            else if (const std::optional<std::size_t> glass = platter(tag)) open.emplace_back(tag.get(), *glass);
            continue;
        }
        for (const auto& [mark, glass] : open)
            if (item.kind != GlassButtonKind || !static_cast<const GlassButtonDrawing*>(list[glass].payload.get())->platter) inside[i].push_back(glass);
        if (item.kind == GlassButtonKind && item.payload)
            if (const auto& effect = static_cast<const GlassButtonDrawing*>(item.payload.get())->effect) open.emplace_back(effect->mark.get(), i);
    }
    return inside;
}

//@own: a leaf's effects with the outermost under one more transform and blur
std::shared_ptr<const Runtime::DrawEffect> Carried(const Runtime::DrawEffect& effect, const Runtime::DrawTransform& way, double blur) {
    auto carried = std::make_shared<Runtime::DrawEffect>(effect);
    if (effect.around) carried->around = Carried(*effect.around, way, blur);
    else carried->space.transform = way.After(effect.space.transform.value_or(Runtime::DrawTransform{})), carried->space.blur = std::hypot(effect.space.blur, blur);
    return carried;
}

// As the graph has a view's own: what cuts the item is outside it.
//@own: an item under one more transform
void Carry(Runtime::DrawItem& item, const Runtime::DrawTransform& way, double blur = 0.0) {
    if (item.effect) {
        item.effect = Carried(*item.effect, way, blur);
        return;
    }
    if (!item.within.transform) {
        if (item.viewport) item.within.clip = Runtime::DrawClip{*item.viewport, 0.0};
        if (item.clip) item.within.clip = item.clip;
        item.clip.reset(), item.viewport.reset();
    }
    item.within.transform = item.within.transform ? way.After(*item.within.transform) : way;
    if (blur > 0.0) item.within.blur = std::hypot(item.within.blur, blur);
}

//@own: an item of a glass's content while the glass comes or goes
void Place(Runtime::DrawItem& item, const GlassContainers::Content& content, Point origin) {
    item.phaseValue = 0.0, item.opacity *= std::clamp(content.effect.opacity, 0.0, 1.0);
    if (content.effect.scaleX == 1.0 && content.effect.scaleY == 1.0 && content.effect.blurRadius <= 0.0 && content.shift.x == 0.0 && content.shift.y == 0.0) return;
    Runtime::DrawTransform way = Runtime::DrawTransform{content.effect.scaleX, 0.0, 0.0, content.effect.scaleY, 0.0, 0.0}.About({content.centre.x - origin.x, content.centre.y - origin.y});
    way.tx += content.shift.x, way.ty += content.shift.y;
    Carry(item, way, std::max(content.effect.blurRadius, 0.0));
}

} // namespace

//@own: the glass of a container's buttons and of a toolbar group's is one leaf, every other item one of its own
std::vector<LeafItems> LeavesOf(Runtime::DrawSpan list) {
    struct Glass {
        std::vector<const int*> tags;
        LeafItems items;
        bool platter = false;
    };
    std::vector<Glass> glasses;
    std::vector<std::pair<std::size_t, LeafItems>> placed;   // where in the list each leaf is drawn
    for (std::size_t i = 0; i < list.size(); ++i) {
        const Runtime::DrawItem& item = list[i];
        // The marks of a toolbar group draw nothing, and its platter has the first one's node.
        if (item.kind == ToolbarGroupBeginKind || item.kind == ToolbarGroupEndKind || item.kind == GlassEffectEndKind) continue;
        if (item.kind != GlassButtonKind || item.payload == nullptr) {
            placed.push_back({i, {i}});
            continue;
        }
        const auto& drawing = *static_cast<const GlassButtonDrawing*>(item.payload.get());
        Glass own;
        if (drawing.container) own.tags.push_back(drawing.container->tag.get());
        if (drawing.toolbarGroup) own.tags.push_back(drawing.toolbarGroup.get());
        // What a glass effect or a platter is under is drawn after it.
        own.items = {i}, own.platter = drawing.platter || drawing.effect;
        // The groups it is of become one with it.
        for (auto it = glasses.begin(); it != glasses.end();) {
            if (std::ranges::find_first_of(it->tags, own.tags) == it->tags.end()) {
                ++it;
                continue;
            }
            own.tags.insert(own.tags.end(), it->tags.begin(), it->tags.end());
            own.items.insert(own.items.end(), it->items.begin(), it->items.end());
            own.platter = own.platter || it->platter;
            it = glasses.erase(it);
        }
        glasses.push_back(std::move(own));
    }
    for (Glass& glass : glasses) {
        std::ranges::sort(glass.items);
        const std::size_t at = glass.platter ? glass.items.front() : glass.items.back();
        placed.emplace_back(at, std::move(glass.items));
    }
    std::ranges::sort(placed, {}, &std::pair<std::size_t, LeafItems>::first);
    std::vector<LeafItems> leaves;
    for (auto& [at, items] : placed) leaves.push_back(std::move(items));
    return leaves;
}

//@own: the buttons with their flexes and glows
void HostedLeaf::UpdateButtons(const LeafFrame& frame, Runtime::DrawSpan items, std::vector<Render::Layer*>& order) {
    if (!buttons_) buttons_ = GlassButtonLayers::Create(frame.context, frame.fonts);
    std::vector<GlassFlexTransform> flex;
    std::vector<Material::Glow::GlowValues> glow;
    carried_.clear();
    if (frame.time) {
        const GlassButtonScene rest = GlassButtonSceneOf(items, frame.origin, frame.scale);
        for (std::size_t i = 0; i < items.size(); ++i) {
            GlassFlexTransform transform{};
            Material::Glow::GlowValues values{};
            if (GlassButtonMotion* const motion = MotionOf(items[i]); motion != nullptr && i < rest.hits.size()) {
                motion->Step(rest.hits[i], *frame.time);
                transform = motion->Flex(), values = motion->Glow();
                moving_ = moving_ || motion->NeedsFrame();
                const GlassFlexMatrix way = GlassFlexPathMatrix(transform, rest.hits[i].glassFrame);
                const auto& drawing = *static_cast<const GlassButtonDrawing*>(items[i].payload.get());
                if ((drawing.effect || drawing.platter) && !GlassFlexMatrixIsIdentity(way))
                    carried_[i] = {way.a, 0.0, 0.0, way.d, way.tx + (way.a - 1.0) * frame.origin.x, way.ty + (way.d - 1.0) * frame.origin.y};
            }
            flex.push_back(transform), glow.push_back(values);
        }
    }
    GlassButtonScene scene = GlassButtonSceneOf(items, frame.origin, frame.scale, flex, glow, buttons_->Adapted());
    if (frame.replaces)
        for (GlassButtonOverlay& overlay : scene.overlays)
            if (overlay.kind == GlassButtonPart::Kind::Symbol && overlay.button < items.size()) overlay.changes = frame.replaces->Of(items[overlay.button].node);
    containers_.Step(scene, items, frame.origin, frame.scale, frame.now);
    moving_ = moving_ || containers_.Moving();
    buttons_->Update(frame.layers, scene, frame.body, frame.scale, frame.now);
    const std::span<const std::optional<Appearance>> adapted = buttons_->Adapted();
    for (std::size_t i = 0; i < items.size() && i < adapted.size(); ++i)
        if (const auto& effect = static_cast<const GlassButtonDrawing*>(items[i].payload.get())->effect; effect && effect->adapted && !items[i].leaving) effect->adapted(adapted[i]);
    // While the glasses of a container are on their way their views' fades are the container's.
    if (!containers_.Contents().empty()) {
        Fade(buttons_->Root(), items.front().opacity);
        return order.push_back(&buttons_->Root());
    }
    // Seam GlassGroupOpacity: buttons of one glass at different opacities are drawn at their own nowhere.
    const double opacity = Runtime::ShownOpacity(items.front());
    Fade(buttons_->Root(), std::ranges::all_of(items, [&](const Runtime::DrawItem& item) { return Runtime::ShownOpacity(item) == opacity; }) ? opacity : 1.0);
    order.push_back(&buttons_->Root());
}

//@own: a control as parts and glasses, each kind's by its own maker
void HostedLeaf::UpdateParts(const LeafFrame& frame, const Runtime::DrawItem& shown, std::vector<Render::Layer*>& order) {
    // A mirrored leaf is made from left to right, cut by what cuts it as the mirror shows that, and then mirrored whole.
    const std::optional<Runtime::DrawItem> made = shown.mirrored ? std::optional(Unmirrored(shown)) : std::nullopt;
    const Runtime::DrawSpan item(made ? &*made : &shown, 1);
    const Point origin = frame.origin;
    const double scale = frame.scale;
    std::vector<ControlOverlay> parts;
    std::vector<ControlGlass> glasses;
    if (frame.formBoxes) AppendGroupedFormParts(item, origin, parts);
    AppendTabPanes(item, origin, scale, parts);
    AppendPrimitives(item, origin, parts, frame.replaces);
    AppendGlassBackgrounds(item, origin, scale, glasses);
    AppendPushButtons(item, origin, parts);
    AppendPopUpButtons(item, origin, parts);
    AppendControlGroups(item, origin, parts);
    AppendSteppers(item, origin, parts);
    AppendTables(item, origin, parts);
    AppendDatePickers(item, origin, parts);
    moving_ = AppendProgressBars(item, origin, frame.time, parts) || moving_;
    moving_ = AppendSpinners(item, origin, frame.time, parts) || moving_;
    moving_ = AppendDrawn(item, origin, frame.time, scale, parts) || moving_;
    AppendCheckboxes(item, origin, parts);
    AppendColorWells(item, origin, parts);
    AppendColorWheels(item, origin, scale, parts);
    moving_ = AppendColorSliders(item, origin, scale, frame.time, parts, glasses) || moving_;
    AppendColorValueFields(item, origin, parts);
    AppendComboBoxes(item, origin, parts);
    AppendTextFieldBezels(item, origin, parts);
    AppendColorImages(item, origin, scale, parts);
    AppendColorPaletteTables(item, origin, parts);
    AppendColorPanelGreyWells(item, origin, parts);
    moving_ = AppendColorPencils(item, origin, frame.time, parts) || moving_;
    moving_ = AppendSegmentedControls(item, origin, scale, frame.time, parts, glasses, parts_.get()) || moving_;
    moving_ = AppendPhoneControls(item, origin, scale, frame.time, parts, glasses) || moving_;
    frame.switches.Append(item, origin, scale, parts, glasses);
    if (item.front().mirrored) {
        const double twice = 2.0 * origin.x + Twice(item.front().frame);
        for (ControlOverlay& part : parts) MirrorPart(part, twice);
        for (ControlGlass& glass : glasses) MirrorGlass(glass, twice);
    }
    // A line of text is laid from its own side.
    if (const auto* const input = dynamic_cast<const TextFieldInput*>(shown.input.get())) {
        const Rect& f = shown.frame;
        const ContainerCut cut(shown, origin, parts);
        const std::optional<Rect>& room = shown.viewport;
        input->Append({origin.x + f.x, origin.y + f.y, f.width, f.height}, room ? std::optional(Rect{origin.x + room->x, origin.y + room->y, room->width, room->height}) : std::nullopt,
                      frame.caret(shown), parts);
    }
    for (const ScrollArea& area : ScrollAreasOf(item, origin))
        for (const Axis axis : {Axis::Horizontal, Axis::Vertical})
            if (std::optional<ControlOverlay> knob = area.model->Knob({area.room.x, area.room.y}, frame.now, frame.appearance, axis)) parts.push_back(std::move(*knob));
    if (!parts_ && parts.empty() && glasses.empty()) return;
    if (!parts_) parts_ = std::make_unique<ControlLayers>(), parts_->SetFonts(frame.context, frame.fonts);
    parts_->SetTime(frame.now);
    parts_->Update(frame.layers, parts, glasses, frame.body, scale);
    Fade(parts_->Root(), FadesItself(item.front()) ? 1.0 : Runtime::ShownOpacity(item.front()));
    order.push_back(&parts_->Root());
}

//@own: the layers of the view's owner, made on first use and again for another type of them
void HostedLeaf::UpdateOwn(const LeafFrame& frame, const Runtime::DrawItem& item, std::vector<Render::Layer*>& order) {
    if (item.payload == nullptr) return;
    const auto& drawing = *static_cast<const LayerViewDrawing*>(item.payload.get());
    if (!own_ || own_->type != drawing.type) own_ = std::make_unique<Own>(drawing.type, drawing.make(frame.context));
    if (!own_->layers) return;
    const Rect& f = item.frame;
    const Point at{frame.origin.x + f.x, frame.origin.y + f.y};
    const Size size{f.width, f.height};
    Render::Layer& root = drawing.root(own_->layers.get());
    SetLayerFrame(own_->place, {at.x, at.y, f.width, f.height});
    SetLayerFrame(root, {0.0, 0.0, f.width, f.height});
    const NextFrame next = drawing.update(own_->layers.get(), {frame.context, frame.layers, frame.fonts, at, size, frame.scale, frame.time, frame.now, frame.appearance});
    moving_ = moving_ || next.moving, due_ = next.at;
    Render::Layer* const inside[] = {&root};
    ArrangeSublayers(own_->place, inside);
    Fade(own_->place, Runtime::ShownOpacity(item));
    own_->cut.Begin();
    order.push_back(own_->cut.Under(own_->place, ContainerBoundsOf(item, frame.origin)));
}

//@own: see the header
void HostedLeaf::Update(const LeafFrame& frame, Runtime::DrawSpan items, std::vector<Render::Layer*>& order) {
    moving_ = false, due_.reset();
    const Runtime::DrawItem& item = items.front();
    const TintScope tint(item.tint);
    if (item.kind == GlassButtonKind) return UpdateButtons(frame, items, order);
    if (item.kind == LayerViewKind) return UpdateOwn(frame, item, order);
    if (item.kind == SearchFieldKind) {
        if (!field_) field_ = SearchFieldLayers::Create(frame.context, frame.fonts);
        field_->Update(frame.layers, SearchFieldSceneOf(items, frame.origin, frame.scale), frame.body, frame.scale, frame.now);
        Fade(field_->Root(), Runtime::ShownOpacity(item));
        order.push_back(&field_->Root());
    } else if (item.kind == SliderKind) {
        if (!slider_) slider_ = std::make_unique<SliderLayers>();
        const std::optional<Runtime::DrawItem> made = item.mirrored ? std::optional(Unmirrored(item)) : std::nullopt;
        SliderScene scene = SliderSceneOf({made ? &*made : &item, 1}, frame.origin, frame.scale, frame.time);
        scene.time = frame.time;
        slider_->Update(frame.layers, scene, frame.body, frame.scale, item.mirrored ? std::optional(2.0 * frame.origin.x + Twice(item.frame)) : std::nullopt);
        Fade(slider_->Root(), Runtime::ShownOpacity(item));
        order.push_back(&slider_->Root());
        return;
    }
    UpdateParts(frame, item, order);
}

//@own: see the header
void HostedLeaf::Wrap(const LeafFrame& frame, const Runtime::DrawItem& item, std::size_t first, std::vector<Render::Layer*>& order, const Runtime::DrawEffect*& group) {
    group = item.effect.get();
    if (order.size() == first || (item.within.Plain() && group == nullptr)) return;
    Render::Layer* one = nullptr;
    std::span<Render::Layer* const> inside = std::span(order).subspan(first);
    if (!item.within.Plain()) one = space_.Wrap(frame, item.within, item.frame, inside), inside = {&one, 1};
    Render::Layer* const out = WrapEffects(frame, group, effects_, inside);
    for (const auto& each : effects_) moving_ = moving_ || each->Moving();
    if (out == nullptr) return;
    order.resize(first);
    order.push_back(out);
}

//@own: the soonest of the owner's next frame and the settle timers of the leaf's adapting glasses
std::optional<double> HostedLeaf::Due() const {
    std::optional<double> soonest = due_;
    for (const std::optional<double> due : {buttons_ ? buttons_->AdaptationDue() : std::nullopt, field_ ? field_->AdaptationDue() : std::nullopt, parts_ ? parts_->AdaptationDue() : std::nullopt})
        if (due && (!soonest || *due < *soonest)) soonest = due;
    return soonest;
}

// The cache's key is the identity of the item: here its node, which a reordered view keeps.
//@re D SwiftUICore DisplayList.ViewUpdater.updateInheritedView
std::vector<Render::Layer*> HostedLeaves::Update(const LeafFrame& frame, Runtime::DrawSpan list, const std::function<Render::Layer*(const Runtime::DrawItem&)>& given) {
    last_ = std::exchange(leaves_, {}), lastGroups_ = std::exchange(groups_, {});
    ++pass_;
    std::vector<Render::Layer*> root;
    // The groups that what is drawn now is in, the outermost first, and what each has so far.
    struct Open {
        const Runtime::DrawEffect* effect;
        std::shared_ptr<Group> layers;
        std::vector<Render::Layer*> order;
    };
    std::vector<Open> open;
    const auto close = [&] {
        Open one = std::move(open.back());
        open.pop_back();
        if (one.order.empty()) return;
        Render::Layer* const own[] = {one.layers->own.Wrap(frame, *one.effect, one.order)};
        const Runtime::DrawEffect* around = one.effect->around.get();
        (open.empty() ? root : open.back().order).push_back(WrapEffects(frame, around, one.layers->around, own));
    };
    std::vector<const Runtime::DrawEffect*> wanted;
    const auto enter = [&](const Runtime::DrawEffect* effect) {
        wanted.clear();
        for (; effect != nullptr; effect = effect->around.get())
            if (effect->Shared()) wanted.push_back(effect);
        std::ranges::reverse(wanted);
        std::size_t same = 0;
        while (same < open.size() && same < wanted.size() && open[same].effect->node == wanted[same]->node) ++same;
        while (open.size() > same) close();
        for (; same < wanted.size(); ++same) {
            GroupKey key{wanted[same]->node, 0};
            while (groups_.contains(key)) ++key.second;
            const auto found = lastGroups_.find(key);
            open.push_back({wanted[same], groups_[key] = found != lastGroups_.end() ? found->second : std::make_shared<Group>(), {}});
        }
    };
    Runtime::DrawList gathered, placed;   // the list as the contents of moving glasses are drawn, once one is
    std::map<std::size_t, std::vector<std::size_t>> inside = ContentsOf(list);
    for (const LeafItems& at : LeavesOf(list)) {
        const Runtime::DrawItem& first = list[at.front()];
        enter(first.effect.get());
        std::vector<Render::Layer*>& order = open.empty() ? root : open.back().order;
        const std::size_t from = order.size();
        const bool picture = first.kind == GraphicIconKind || first.kind == TitlebarAccessoryKind;
        if (picture)
            if (Render::Layer* const layer = given(first)) order.push_back(layer);
        if (picture && first.within.Plain() && !first.effect) continue;
        // A glass keeps its layers while one of its buttons is still there.
        std::shared_ptr<HostedLeaf> leaf;
        for (const std::size_t i : at)
            if (const auto kept = last_.find(list[i].node); !leaf && kept != last_.end() && kept->second->pass != pass_) leaf = kept->second;
        if (!leaf) leaf = std::make_shared<HostedLeaf>();
        leaf->pass = pass_;
        for (const std::size_t i : at) leaves_[list[i].node] = leaf;
        if (picture) {
        } else if (at.size() == 1) {
            leaf->Update(frame, list.subspan(at.front(), 1), order);
        } else {
            gathered.clear();
            for (const std::size_t i : at) gathered.push_back(list[i]);
            leaf->Update(frame, gathered, order);
        }
        // Its glasses are before what is on them.
        if (first.kind == GlassButtonKind && !(leaf->Contents().empty() && leaf->Carried().empty()) && !inside.empty()) {
            if (placed.empty()) placed.assign(list.begin(), list.end()), list = placed;
            for (const auto& [i, glasses] : inside)
                for (const std::size_t glass : glasses)
                    if (const auto own = std::ranges::find(at, glass); own != at.end()) {
                        const auto n = static_cast<std::size_t>(own - at.begin());
                        if (const auto way = leaf->Carried().find(n); way != leaf->Carried().end()) Carry(placed[i], way->second);
                        if (const auto content = leaf->Contents().find(n); content != leaf->Contents().end()) Place(placed[i], content->second, frame.origin);
                    }
        }
        // The buttons of one glass go with the first.
        const Runtime::DrawEffect* group = nullptr;
        leaf->Wrap(frame, first, from, order, group);
    }
    while (!open.empty()) close();
    return root;
}

//@own: see the header
bool HostedLeaves::Moving() const {
    return std::ranges::any_of(leaves_, [](const auto& one) { return one.second->Moving(); }) || std::ranges::any_of(groups_, [](const auto& one) { return one.second->own.Moving(); });
}

//@own: the soonest of the leaves' timers
std::optional<double> HostedLeaves::Due() const {
    std::optional<double> soonest;
    for (const auto& [node, leaf] : leaves_)
        if (const std::optional<double> due = leaf->Due(); due && (!soonest || *due < *soonest)) soonest = due;
    return soonest;
}

} // namespace Glassier::Components
