#include <doctest/doctest.h>

#include <Glassier/Material/GlassRecipe.h>

#include <algorithm>
#include <string>
#include <string_view>

namespace R = Glassier::Material::Recipe;

namespace {

R::GlassConfiguration Word(R::GlassVariant variant, R::GlassAppearance appearance) {
    R::GlassConfiguration configuration;
    configuration.Variant = variant, configuration.Appearance = appearance;
    configuration.Width = 700.0, configuration.Height = 160.0;
    return configuration;
}

const R::FilterInput* Input(const R::ResolvedGlass& glass, std::string_view key) {
    const auto at = std::ranges::find_if(glass.GlassBackground, [&](const R::FilterInput& input) { return key == input.Key; });
    return at == glass.GlassBackground.end() ? nullptr : &*at;
}

} // namespace

TEST_CASE("A recipe's own look laid over it draws the recipe") {
    for (const R::GlassVariant variant : {R::GlassVariant::Text, R::GlassVariant::Clear, R::GlassVariant::Regular})
        for (const R::GlassAppearance appearance : {R::GlassAppearance::Light, R::GlassAppearance::Dark}) {
            CAPTURE(static_cast<int>(variant));
            CAPTURE(static_cast<int>(appearance));
            R::GlassConfiguration configuration = Word(variant, appearance);
            const R::ResolvedGlass recipe = R::ResolveGlass(configuration);
            configuration.Look = R::GlassLookOf(recipe.Parameters);
            const R::ResolvedGlass looked = R::ResolveGlass(configuration);
            CHECK(R::GlassLookOf(looked.Parameters).key == configuration.Look->key);
            for (const R::FilterInput& input : recipe.GlassBackground) {
                CAPTURE(std::string(input.Key));
                const R::FilterInput* const other = Input(looked, input.Key);
                REQUIRE(other != nullptr);
                // A colour of no opacity draws as none.
                if (input.Type == R::FilterInput::Kind::Color && input.Value[3] == 0.0 && other->Type == R::FilterInput::Kind::NilColor) continue;
                CHECK(other->Type == input.Type);
                for (std::size_t i = 0; i < 4; ++i) CHECK(other->Value[i] == doctest::Approx(input.Value[i]).epsilon(1e-5));
            }
        }
}

TEST_CASE("A look's values come back from the parameters it was laid over") {
    R::GlassConfiguration configuration = Word(R::GlassVariant::Text, R::GlassAppearance::Dark);
    R::GlassLook look = R::GlassLookOf(R::ResolveGlass(configuration).Parameters);
    look.darkRim = 0.5, look.key.angle = 30.0, look.shadowOpacity = 0.5, look.bleedOpacity = 1.0, look.bleedDarkens = true;
    look.rim.colour = {0.25f, 0.5f, 0.75f, 1.0f}, look.rim.amount = 0.5, look.dispersion = 6.0;
    configuration.Look = look;
    const R::ResolvedGlass glass = R::ResolveGlass(configuration);
    const R::GlassLook back = R::GlassLookOf(glass.Parameters);
    CHECK(back.darkRim == doctest::Approx(0.5));
    CHECK(back.key.angle == doctest::Approx(30.0));
    CHECK(back.shadowOpacity == doctest::Approx(0.5));
    CHECK(back.bleedOpacity == doctest::Approx(1.0));
    CHECK(back.bleedDarkens);
    CHECK(back.rim.colour.g == doctest::Approx(0.5).epsilon(1e-4));
    CHECK(Input(glass, "inputAberrationAmount") != nullptr);
}
