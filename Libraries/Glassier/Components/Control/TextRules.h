#pragma once

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/LabelMeasure.h>

#include <vector>

namespace Glassier::Components {

// The line under a text's part, parted around the letters that go through it, or the one through it, whose letters stand on `baseline`.
void AppendTextRule(const LabelMeasure& measure, const ControlOverlay& text, double baseline, bool through, const Color& color, std::vector<ControlOverlay>& parts);

} // namespace Glassier::Components
