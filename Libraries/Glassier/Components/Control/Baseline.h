#pragma once

#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Runtime/View.h>

#include <functional>
#include <optional>

namespace Glassier::Components {

// The text baselines of a control whose one line is in its middle, for the controls and the texts beside it in a stack by them.
//@own: the line's cell in the middle of the control's height
inline std::function<std::optional<double>(Runtime::AlignmentKey, Size)> MiddleLine(const LabelMeasure* measure, double pointSize, double lineHeight) {
    const std::optional<double> ascent = measure ? measure->Ascent(pointSize, false) : std::nullopt;
    if (!ascent) return {};
    return [below = *ascent - lineHeight * 0.5](Runtime::AlignmentKey key, Size size) -> std::optional<double> {
        if (key == Runtime::AlignmentKey::Vertical(Runtime::VerticalAlignment::FirstTextBaseline) || key == Runtime::AlignmentKey::Vertical(Runtime::VerticalAlignment::LastTextBaseline)) return size.height * 0.5 + below;
        return std::nullopt;
    };
}

} // namespace Glassier::Components
