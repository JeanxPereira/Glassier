#include <Glassier/Components/GlassEffectContainer.h>

#include <utility>

namespace Glassier::Components {

//@own: no container above a view until GlassEffectContainer sets one
GlassContainerKey::Value GlassContainerKey::DefaultValue() {
    return std::nullopt;
}

namespace {

// The tag is the container's as long as the view is there, so that its glasses are known from one description to the next.
struct GlassEffectContainerView {
    std::optional<double> spacing;
    Runtime::Element content;
    Runtime::State<std::shared_ptr<const int>> tag = std::make_shared<const int>(0);
    //@own: the container as an environment value over its content (see GlassEffectContainer.h)
    Runtime::Element body() { return Runtime::Element(content).Environment<GlassContainerKey>(GlassContainerScope{*tag, spacing}); }
};

} // namespace

//@own: see the header
Runtime::Element GlassEffectContainer(std::optional<double> spacing, Runtime::Element content) {
    return GlassEffectContainerView{spacing, std::move(content)};
}

} // namespace Glassier::Components
