#pragma once

#include <string>
#include <vector>

// The language matcher CoreFoundation hands a bundle's localizations to: libicucore's ualoc_localizationsToUse, ported
// from its reading (Notes\CoreFoundation\LocalizedStrings26B131.md, section 5), with the system's ICU underneath.
namespace Glassier::Asset {

// The entries of `available` to use for the preferences `preferred` (best first): the first preference with a match
// decides; the match comes first, then the other entries on its parent chain. Empty when nothing matches (or "zxx"
// when `available` has it).
std::vector<std::string> LocalizationsToUse(const std::vector<std::string>& preferred, const std::vector<std::string>& available);

} // namespace Glassier::Asset
