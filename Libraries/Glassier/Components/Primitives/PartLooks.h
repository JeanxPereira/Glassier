#pragma once

#include <Glassier/Components/ControlParts.h>

#include <memory>
#include <string>

// What the drawn views and the Canvas take a part's size and picture from.
namespace Glassier::Components {

// The size of a look's text in one line, in its weight.
Size TextLineSize(const LabelMeasure& measure, const ControlOverlay& look, double scale);
// A key of the image's own for as long as it lives.
std::string KeyOf(const std::shared_ptr<const Image>& image);

} // namespace Glassier::Components
