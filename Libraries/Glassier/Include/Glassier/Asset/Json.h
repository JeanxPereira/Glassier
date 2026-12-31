#pragma once

#include <Glassier/Asset/PropertyList.h>

#include <string>
#include <string_view>

namespace Glassier::Asset {

// A JSON text read whole into the property list's Value: an object is a Dictionary, a number a Real; a null entry is left out.
bool ParseJson(std::string_view text, Value* value, std::string* error);

} // namespace Glassier::Asset
