#pragma once

#include <Glassier/Runtime/View.h>

#include <string>

// The count at the end of a row (SwiftUI's badge(_:) in a list, DesignLibrary's Badge, 26B131; Notes\SwiftUI\LinkHelpBadge26B131.md): a small
// grey text, or a prominent one in white on a red capsule.
namespace Glassier::Components {

struct BadgeView {
    std::string text;
    bool prominent = false;   // badgeProminence(.increased)
    Runtime::Element body() const;
};

} // namespace Glassier::Components
