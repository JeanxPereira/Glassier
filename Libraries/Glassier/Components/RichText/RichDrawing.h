#pragma once

#include <Glassier/Components/AttributedString.h>
#include <Glassier/Components/TextEditor.h>

#include <memory>
#include <string>
#include <vector>

// What Text and TextEditor share of a text whose parts have looks of their own.
namespace Glassier::Components {

// The looks of a text as an editor's styles, those not seen before added to `looks`; and back.
Runtime::StyleSpans StylesOf(const AttributedString& text, TextLooks& looks);
AttributedString Attributed(const std::string& text, const Runtime::StyleSpans& styles, const TextLooks& looks);
// How each is laid out, with `font` where it says none.
std::vector<TextLines::Span> SpansOf(const std::string& text, const Runtime::StyleSpans& styles, const TextLooks& looks, const Font& font);

// What a part's look is in place of where it says nothing.
struct RichStyle {
    Color color;                 // the text's
    Color link;                  // a link's
    bool linkUnderlined = false;
    TextRule underline = {}, strikethrough = {};   // those of the whole
    float opacity = 1.0f;        // of its own colours too
    std::shared_ptr<const LabelMeasure> measure = {};   // the lines under it and through it are its fonts'; none without one
};
// linkColor, or the tint of the view whose body runs.
Color LinkColor(Appearance appearance);

// Some of a line's run, from an x and over a baseline, `width` wide.
void AppendRich(const TextLines::Run& run, std::string written, const TextAttributes& look, const RichStyle& style, double x, double baseline, double width, std::vector<ControlOverlay>& parts);

} // namespace Glassier::Components
