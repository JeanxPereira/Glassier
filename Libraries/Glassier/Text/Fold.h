#pragma once

#include <string>
#include <string_view>

namespace Glassier::Text {

// A text as a search that takes no notice of case or accents compares it (NSCaseInsensitiveSearch | NSDiacriticInsensitiveSearch): small letters,
// those of the Latin blocks without their marks. The other scripts' own folding is not here.
std::u32string FoldedForSearch(std::string_view utf8);
// Whether a text begins with another so compared; an empty one begins none.
bool BeginsWithFolded(std::string_view text, const std::u32string& folded);

} // namespace Glassier::Text
