#pragma once

#include "EmojiFont.h"

#include <Glassier/Text/FontCascade.h>

#include <cstddef>
#include <memory>
#include <string_view>
#include <vector>

#include <hb.h>

namespace Glassier::Text {

// A piece of a line in one font, one script and one direction.
struct TextRun {
    std::size_t from = 0, to = 0;   // bytes
    bool rightToLeft = false;
    bool emoji = false;             // of the emoji font, whose emoji each stay whole
    hb_script_t script = HB_SCRIPT_LATIN;
    FontCascade::Found font;        // its face null: the line's own
};

// Whether the first letter of a line that has a direction is written from right to left.
bool StartsRightToLeft(std::string_view utf8);

// A line's pieces from left to right as they are drawn, whose direction is that of its first letter that has one.
// A letter no font at hand has stays the line's own.
std::vector<TextRun> TextRuns(const FontFace& face, FontCascade* cascade, const EmojiFont* emoji, std::string_view utf8, double weight, double pointSize);

} // namespace Glassier::Text
