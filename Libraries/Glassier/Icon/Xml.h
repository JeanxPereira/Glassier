#pragma once

// A small reader of XML: elements, attributes and the text between them. No entities of a document's own, no validation.

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Glassier::Icon {

struct XmlElement {
    std::string name;   // without its prefix
    std::vector<std::pair<std::string, std::string>> attributes;
    std::vector<XmlElement> children;
    std::string text;
    const std::string* Attribute(std::string_view name) const;
};

// Null when the text is not well formed.
std::unique_ptr<XmlElement> ReadXml(std::string_view text);

} // namespace Glassier::Icon
