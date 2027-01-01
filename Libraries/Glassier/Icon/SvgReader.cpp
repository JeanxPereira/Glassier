// The SVG of an icon's drawing: shapes, groups, gradients, picture patterns, clips, masks, the filters an export writes, and styles by
// attribute, by `style` and by a sheet of plain selectors. What is none of these is named in the notes.
#include "Icon/ColorNames.h"
#include "Icon/VectorArt.h"
#include "Icon/Xml.h"

#include <Glassier/Icon/IconRendering.h>
#include <Glassier/Platform/ImageIo.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <map>
#include <numbers>
#include <set>

namespace Glassier::Icon {

namespace {

constexpr double kDegree = std::numbers::pi / 180.0;
constexpr int kDeepestReference = 24;

//@own: a text without the spaces about it
std::string_view Trimmed(std::string_view s) {
    while (!s.empty() && static_cast<unsigned char>(s.front()) <= ' ') s.remove_prefix(1);
    while (!s.empty() && static_cast<unsigned char>(s.back()) <= ' ') s.remove_suffix(1);
    return s;
}

// The numbers of a text, one after another.
struct Numbers {
    std::string_view text;
    std::size_t at = 0;

    void Apart() {
        while (at < text.size() && (static_cast<unsigned char>(text[at]) <= ' ' || text[at] == ',')) ++at;
    }
    std::optional<double> Next() {
        Apart();
        std::size_t from = at;
        if (from < text.size() && text[from] == '+') ++from;
        double value = 0;
        const auto [end, failed] = std::from_chars(text.data() + from, text.data() + text.size(), value);
        if (failed != std::errc() || !std::isfinite(value)) return std::nullopt;
        at = static_cast<std::size_t>(end - text.data());
        return value;
    }
    // An arc's flag is one digit, whatever follows it.
    std::optional<bool> Flag() {
        Apart();
        if (at >= text.size() || (text[at] != '0' && text[at] != '1')) return std::nullopt;
        return text[at++] == '1';
    }
    std::vector<double> All() {
        std::vector<double> out;
        while (const std::optional<double> value = Next()) out.push_back(*value);
        return out;
    }
};

//@own: a length in the drawing's units; a percentage is of `whole`
std::optional<double> Length(std::string_view text, double whole) {
    Numbers numbers{Trimmed(text)};
    const std::optional<double> value = numbers.Next();
    if (!value) return std::nullopt;
    const std::string_view unit = Trimmed(numbers.text.substr(numbers.at));
    if (unit == "%") return *value / 100.0 * whole;
    if (unit == "pt") return *value * 4.0 / 3.0;
    if (unit == "pc") return *value * 16.0;
    if (unit == "in") return *value * 96.0;
    if (unit == "cm") return *value * 96.0 / 2.54;
    if (unit == "mm") return *value * 96.0 / 25.4;
    return *value;
}

//@own: an elliptic arc as cubics (the SVG recommendation's implementation notes)
void AddArc(std::vector<Material::PathSegment>& out, Point from, double rx, double ry, double turned, bool large, bool sweep, Point to) {
    using Kind = Material::PathSegment::Kind;
    rx = std::abs(rx), ry = std::abs(ry);
    if (from == to) return;
    if (rx == 0 || ry == 0) return out.push_back({Kind::Line, {to, {}, {}}});
    const double cosine = std::cos(turned * kDegree), sine = std::sin(turned * kDegree);
    const double dx = (from.x - to.x) / 2, dy = (from.y - to.y) / 2, x = cosine * dx + sine * dy, y = -sine * dx + cosine * dy;
    const double over = x * x / (rx * rx) + y * y / (ry * ry);
    if (over > 1) rx *= std::sqrt(over), ry *= std::sqrt(over);
    const double below = rx * rx * y * y + ry * ry * x * x;
    const double k = (large == sweep ? -1 : 1) * std::sqrt(std::max(0.0, (rx * rx * ry * ry - below) / below));
    const double cx = k * rx * y / ry, cy = -k * ry * x / rx;
    const Point middle{cosine * cx - sine * cy + (from.x + to.x) / 2, sine * cx + cosine * cy + (from.y + to.y) / 2};
    const double start = std::atan2((y - cy) / ry, (x - cx) / rx);
    double span = std::atan2((-y - cy) / ry, (-x - cx) / rx) - start;
    if (sweep && span < 0) span += 2 * std::numbers::pi;
    if (!sweep && span > 0) span -= 2 * std::numbers::pi;
    const int n = std::max(1, static_cast<int>(std::ceil(std::abs(span) / (std::numbers::pi / 2) - 1e-9)));
    const double step = span / n, reach = 4.0 / 3.0 * std::tan(step / 4);
    const auto at = [&](double u, double v) { return Point{middle.x + cosine * rx * u - sine * ry * v, middle.y + sine * rx * u + cosine * ry * v}; };
    for (int i = 0; i < n; ++i) {
        const double a = start + step * i, b = a + step;
        out.push_back({Kind::Cubic, {at(std::cos(a) - reach * std::sin(a), std::sin(a) + reach * std::cos(a)), at(std::cos(b) + reach * std::sin(b), std::sin(b) - reach * std::cos(b)),
                                     i + 1 == n ? to : at(std::cos(b), std::sin(b))}});
    }
}

//@own: a path's text, as far as it reads
ArtPath ReadPath(std::string_view text) {
    using Kind = Material::PathSegment::Kind;
    ArtPath out;
    Numbers numbers{text};
    Point at{}, start{}, control{};
    char command = 0, before = 0;
    bool open = false;
    const auto into = [&]() -> std::vector<Material::PathSegment>& {
        if (!open) out.push_back({{{Kind::Move, {at, {}, {}}}}, false}), start = at, open = true;
        return out.back().segments;
    };
    while (true) {
        numbers.Apart();
        if (numbers.at >= text.size()) break;
        const char c = text[numbers.at];
        if ((c | 32) >= 'a' && (c | 32) <= 'z') command = c, ++numbers.at;
        else if (command == 0 || (command | 32) == 'z') break;
        const bool relative = command >= 'a';
        const char kind = static_cast<char>(command | 32);
        if (kind == 'z') {
            if (open) out.back().closed = true;
            open = false, at = start, before = kind;
            continue;
        }
        std::array<double, 7> v{};
        const int count = kind == 'h' || kind == 'v' ? 1 : kind == 'm' || kind == 'l' || kind == 't' ? 2 : kind == 's' || kind == 'q' ? 4 : kind == 'c' ? 6 : kind == 'a' ? 7 : 0;
        bool reads = count > 0;
        for (int i = 0; i < count && reads; ++i) {
            if (kind == 'a' && (i == 3 || i == 4)) {
                const std::optional<bool> flag = numbers.Flag();
                reads = flag.has_value(), v[static_cast<std::size_t>(i)] = flag.value_or(false) ? 1 : 0;
            } else {
                const std::optional<double> value = numbers.Next();
                reads = value.has_value(), v[static_cast<std::size_t>(i)] = value.value_or(0);
            }
        }
        if (!reads) break;
        const Point base = relative ? at : Point{};
        const auto point = [&](std::size_t i) { return Point{base.x + v[i], base.y + v[i + 1]}; };
        const auto quadratic = [&](Point q, Point to) {
            into().push_back({Kind::Cubic, {{at.x + (q.x - at.x) * 2 / 3, at.y + (q.y - at.y) * 2 / 3}, {to.x + (q.x - to.x) * 2 / 3, to.y + (q.y - to.y) * 2 / 3}, to}});
            control = q, at = to;
        };
        const auto cubic = [&](Point p, Point q, Point to) { into().push_back({Kind::Cubic, {p, q, to}}), control = q, at = to; };
        const auto line = [&](Point to) { into().push_back({Kind::Line, {to, {}, {}}}), at = to; };
        const Point mirrored{2 * at.x - control.x, 2 * at.y - control.y};
        switch (kind) {
            case 'm': open = false, at = point(0), into(), command = relative ? 'l' : 'L'; break;
            case 'l': line(point(0)); break;
            case 'h': line({base.x + v[0], at.y}); break;
            case 'v': line({at.x, base.y + v[0]}); break;
            case 'c': cubic(point(0), point(2), point(4)); break;
            case 's': cubic(before == 'c' || before == 's' ? mirrored : at, point(0), point(2)); break;
            case 'q': quadratic(point(0), point(2)); break;
            case 't': quadratic(before == 'q' || before == 't' ? mirrored : at, point(0)); break;
            case 'a': {
                const Point to = point(5);
                AddArc(into(), at, v[0], v[1], v[2], v[3] != 0, v[4] != 0, to), at = to;
                break;
            }
            default: break;
        }
        before = kind;
    }
    return out;
}

//@own: a transform attribute
Affine ReadTransform(std::string_view text) {
    Affine out;
    while (true) {
        const std::size_t open = text.find('('), close = text.find(')', open == std::string_view::npos ? 0 : open);
        if (open == std::string_view::npos || close == std::string_view::npos) return out;
        std::string_view name = Trimmed(text.substr(0, open));
        while (!name.empty() && name.front() == ',') name = Trimmed(name.substr(1));
        const std::vector<double> v = Numbers{text.substr(open + 1, close - open - 1)}.All();
        text.remove_prefix(close + 1);
        const auto at = [&](std::size_t i, double otherwise) { return i < v.size() ? v[i] : otherwise; };
        if (v.empty()) continue;
        if (name == "matrix" && v.size() == 6) out = out * Affine{v[0], v[1], v[2], v[3], v[4], v[5]};
        else if (name == "translate") out = out * Affine{1, 0, 0, 1, v[0], at(1, 0)};
        else if (name == "scale") out = out * Affine{v[0], 0, 0, at(1, v[0]), 0, 0};
        else if (name == "skewX") out = out * Affine{1, 0, std::tan(v[0] * kDegree), 1, 0, 0};
        else if (name == "skewY") out = out * Affine{1, std::tan(v[0] * kDegree), 0, 1, 0, 0};
        else if (name == "rotate") {
            const double c = std::cos(v[0] * kDegree), s = std::sin(v[0] * kDegree), x = at(1, 0), y = at(2, 0);
            out = out * Affine{c, s, -s, c, x - c * x + s * y, y - s * x - c * y};
        }
    }
}

//@own: bytes written in base 64
std::vector<std::uint8_t> Base64(std::string_view text) {
    std::vector<std::uint8_t> out;
    std::uint32_t held = 0;
    int bits = 0;
    for (const char c : text) {
        const int value = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' || c == '-' ? 62 : c == '/' || c == '_' ? 63 : -1;
        if (value < 0) continue;
        held = held << 6 | static_cast<std::uint32_t>(value), bits += 6;
        if (bits >= 8) bits -= 8, out.push_back(static_cast<std::uint8_t>(held >> bits));
    }
    return out;
}

// What an element hands on to those inside it.
struct Style {
    std::string fill = "black", stroke = "none", color = "black";
    double fillOpacity = 1, strokeOpacity = 1;
    bool evenOdd{}, clipEvenOdd{}, hidden{};
    ArtStroke line;
};

struct Rule {
    std::string selector;   // `name`, `.class` or `#id`
    std::vector<std::pair<std::string, std::string>> properties;
};

//@own: `name: value; ...`
std::vector<std::pair<std::string, std::string>> Declarations(std::string_view text) {
    std::vector<std::pair<std::string, std::string>> out;
    while (!text.empty()) {
        std::size_t end = 0;
        // A semicolon inside brackets is a data address's own.
        for (int inside = 0; end < text.size() && (text[end] != ';' || inside > 0); ++end) inside += text[end] == '(' ? 1 : text[end] == ')' ? -1 : 0;
        const std::string_view one = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        const std::size_t colon = one.find(':');
        if (colon == std::string_view::npos) continue;
        std::string_view value = Trimmed(one.substr(colon + 1));
        if (const std::size_t important = value.find('!'); important != std::string_view::npos) value = Trimmed(value.substr(0, important));
        out.emplace_back(Trimmed(one.substr(0, colon)), value);
    }
    return out;
}

// One document on its way to a VectorArt.
class Builder {
public:
    Builder(VectorArt& art, bool displayP3) : art_(art), displayP3_(displayP3) {}

    void Read(const XmlElement& root) {
        Collect(root);
        Children(root, {}, {}, art_.nodes, 0);
    }

private:
    VectorArt& art_;
    bool displayP3_;
    std::map<std::string, const XmlElement*> ids_;
    std::vector<Rule> rules_;
    std::map<const XmlElement*, std::optional<std::size_t>> pictures_;

    void Note(const std::string& text) {
        if (std::ranges::find(art_.notes, text) == art_.notes.end()) art_.notes.push_back(text);
    }

    void Collect(const XmlElement& element) {
        if (const std::string* id = element.Attribute("id")) ids_.emplace(*id, &element);
        if (element.name == "style") Sheet(element.text);
        for (const XmlElement& child : element.children) Collect(child);
    }

    void Sheet(std::string_view text) {
        std::string plain;
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text.substr(i).starts_with("/*")) {
                const std::size_t end = text.find("*/", i + 2);
                if (end == std::string_view::npos) break;
                i = end + 1;
            } else {
                plain += text[i];
            }
        }
        for (std::string_view rest = plain;;) {
            const std::size_t open = rest.find('{'), close = rest.find('}', open == std::string_view::npos ? 0 : open);
            if (open == std::string_view::npos || close == std::string_view::npos) return;
            const auto properties = Declarations(rest.substr(open + 1, close - open - 1));
            for (std::string_view names = rest.substr(0, open); !names.empty();) {
                const std::size_t comma = std::min(names.find(','), names.size());
                rules_.push_back({std::string(Trimmed(names.substr(0, comma))), properties});
                names.remove_prefix(std::min(comma + 1, names.size()));
            }
            rest.remove_prefix(close + 1);
        }
    }

    // How closely a rule's selector names the element: 0 not at all.
    static int Names(const std::string& selector, const XmlElement& element) {
        if (selector.starts_with('#')) {
            const std::string* id = element.Attribute("id");
            return id && std::string_view(selector).substr(1) == *id ? 3 : 0;
        }
        if (selector.starts_with('.')) {
            const std::string* classes = element.Attribute("class");
            if (!classes) return 0;
            for (std::string_view rest = *classes; !rest.empty();) {
                const std::size_t space = std::min(rest.find(' '), rest.size());
                if (rest.substr(0, space) == std::string_view(selector).substr(1)) return 2;
                rest.remove_prefix(std::min(space + 1, rest.size()));
            }
            return 0;
        }
        return selector == element.name ? 1 : 0;
    }

    // What the element says of a property: in `style`, else in the sheet, else in an attribute.
    std::optional<std::string> Said(const XmlElement& element, std::string_view property) const {
        const auto of = [&](const std::vector<std::pair<std::string, std::string>>& list) -> const std::string* {
            const std::string* found = nullptr;
            for (const auto& [name, value] : list)
                if (name == property) found = &value;
            return found;
        };
        if (const std::string* style = element.Attribute("style"))
            if (const auto list = Declarations(*style); const std::string* value = of(list)) return *value;
        const std::string* best = nullptr;
        int closest = 1;
        for (const Rule& rule : rules_)
            if (const int close = Names(rule.selector, element); close >= closest)
                if (const std::string* value = of(rule.properties)) best = value, closest = close;
        if (best) return *best;
        if (const std::string* attribute = element.Attribute(property)) return *attribute;
        return std::nullopt;
    }

    double Number(const XmlElement& element, std::string_view name, double otherwise, double whole = 1.0) const {
        const std::string* text = element.Attribute(name);
        return text ? Length(*text, whole).value_or(otherwise) : otherwise;
    }
    double Share(const std::optional<std::string>& text, double otherwise) const { return text ? std::clamp(Length(*text, 1.0).value_or(otherwise), 0.0, 1.0) : otherwise; }

    const XmlElement* Referred(std::string_view text) const {
        text = Trimmed(text);
        if (text.starts_with("url(")) {
            text = Trimmed(text.substr(4, text.find(')') == std::string_view::npos ? std::string_view::npos : text.find(')') - 4));
            if (text.size() > 1 && (text.front() == '"' || text.front() == '\'')) text = text.substr(1, text.size() - 2);
        }
        if (!text.starts_with('#')) return nullptr;
        const auto found = ids_.find(std::string(text.substr(1)));
        return found == ids_.end() ? nullptr : found->second;
    }

    // A colour's text; none when it is no colour.
    std::optional<Color> ReadColor(std::string_view text, const Style& style) {
        text = Trimmed(text);
        bool p3 = displayP3_;
        std::optional<Color> color;
        if (text == "currentColor" || text == "currentcolor") return style.color == "currentColor" ? Color{0, 0, 0, 1} : ReadColor(style.color, {});
        if (text == "transparent") return Color{};
        if (text.starts_with('#')) {
            const std::string_view digits = text.substr(1);
            std::uint32_t value = 0;
            const auto [end, failed] = std::from_chars(digits.data(), digits.data() + digits.size(), value, 16);
            if (failed != std::errc() || end != digits.data() + digits.size()) return std::nullopt;
            const auto part = [&](int shift, std::uint32_t mask) { return static_cast<float>(value >> shift & mask) / static_cast<float>(mask); };
            if (digits.size() == 3) color = Color{part(8, 15), part(4, 15), part(0, 15), 1};
            else if (digits.size() == 4) color = Color{part(12, 15), part(8, 15), part(4, 15), part(0, 15)};
            else if (digits.size() == 6) color = Color{part(16, 255), part(8, 255), part(0, 255), 1};
            else if (digits.size() == 8) color = Color{part(24, 255), part(16, 255), part(8, 255), part(0, 255)};
        } else if (const std::size_t open = text.find('('); open != std::string_view::npos && text.ends_with(')')) {
            const std::string_view name = Trimmed(text.substr(0, open));
            std::string_view inside = Trimmed(text.substr(open + 1, text.size() - open - 2));
            double whole = 255.0;
            if (name == "color") {
                p3 = inside.starts_with("display-p3");
                if (!p3 && !inside.starts_with("srgb ")) return std::nullopt;
                inside.remove_prefix(inside.find(' ')), whole = 1.0;
            } else if (name != "rgb" && name != "rgba") {
                return std::nullopt;
            }
            std::vector<double> v;
            for (Numbers numbers{inside}; v.size() < 4;) {
                numbers.Apart();
                if (numbers.at < inside.size() && inside[numbers.at] == '/') ++numbers.at;
                const std::optional<double> value = numbers.Next();
                if (!value) break;
                const bool percent = numbers.at < inside.size() && inside[numbers.at] == '%';
                if (percent) ++numbers.at;
                v.push_back(percent ? *value / 100.0 : v.size() == 3 ? *value : *value / whole);
            }
            if (v.size() < 3) return std::nullopt;
            color = Color{static_cast<float>(v[0]), static_cast<float>(v[1]), static_cast<float>(v[2]), static_cast<float>(v.size() > 3 ? v[3] : 1.0)};
        } else {
            std::string lower(text);
            for (char& c : lower)
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c | 32);
            const auto found = std::ranges::lower_bound(kNamedColors, std::string_view(lower), {}, &NamedColor::name);
            if (found != std::end(kNamedColors) && found->name == lower)
                color = Color{static_cast<float>(found->rgb >> 16) / 255.0f, static_cast<float>(found->rgb >> 8 & 255) / 255.0f, static_cast<float>(found->rgb & 255) / 255.0f, 1};
        }
        if (!color || !p3) return color;
        Color converted = SRGBFromDisplayP3(*color);
        converted.a = color->a;
        return converted;
    }

    // A gradient's attribute, from it or from the one it is made after.
    const std::string* Inherited(const XmlElement& element, std::string_view name) const {
        const XmlElement* at = &element;
        for (int i = 0; at && i < kDeepestReference; ++i) {
            if (const std::string* value = at->Attribute(name)) return value;
            const std::string* href = at->Attribute("href");
            at = href ? Referred(*href) : nullptr;
        }
        return nullptr;
    }

    std::shared_ptr<const ArtGradient> ReadGradient(const XmlElement& element, const Extent& box, double opacity, const Style& style) {
        ArtGradient out;
        out.radial = element.name == "radialGradient";
        const std::string* units = Inherited(element, "gradientUnits");
        const bool user = units && *units == "userSpaceOnUse";
        if (const std::string* transform = Inherited(element, "gradientTransform")) out.toUser = ReadTransform(*transform);
        if (!user) {
            const double width = box.right - box.left, height = box.bottom - box.top;
            if (!(width > 0) || !(height > 0)) return nullptr;
            out.toUser = Affine{width, 0, 0, height, box.left, box.top} * out.toUser;
        }
        const double width = user ? art_.box.width : 1, height = user ? art_.box.height : 1;
        const auto number = [&](std::string_view name, double otherwise, double whole) {
            const std::string* text = Inherited(element, name);
            return text ? Length(*text, whole).value_or(otherwise) : otherwise;
        };
        if (out.radial) {
            out.middle = {number("cx", width / 2, width), number("cy", height / 2, height)};
            out.radius = number("r", std::hypot(width, height) / std::numbers::sqrt2 / 2, std::hypot(width, height) / std::numbers::sqrt2);
            out.focus = {number("fx", out.middle.x, width), number("fy", out.middle.y, height)};
            if (!(out.radius > 0)) return nullptr;
        } else {
            out.from = {number("x1", 0, width), number("y1", 0, height)};
            out.to = {number("x2", width, width), number("y2", 0, height)};
            if (out.from == out.to) return nullptr;
        }
        if (const std::string* spread = Inherited(element, "spreadMethod")) out.spread = *spread == "reflect" ? 1 : *spread == "repeat" ? 2 : 0;
        const XmlElement* holder = &element;
        const auto stops = [](const XmlElement& of) { return std::ranges::any_of(of.children, [](const XmlElement& child) { return child.name == "stop"; }); };
        for (int i = 0; holder && !stops(*holder) && i < kDeepestReference; ++i) {
            const std::string* href = holder->Attribute("href");
            holder = href ? Referred(*href) : nullptr;
        }
        if (!holder) return nullptr;
        for (const XmlElement& child : holder->children) {
            if (child.name != "stop") continue;
            Color color = ReadColor(Said(child, "stop-color").value_or("black"), style).value_or(Color{0, 0, 0, 1});
            color.a *= static_cast<float>(Share(Said(child, "stop-opacity"), 1.0) * opacity);
            const double at = std::clamp(Number(child, "offset", 0.0), 0.0, 1.0);
            out.stops.push_back({out.stops.empty() ? at : std::max(at, out.stops.back().at), color});
        }
        if (out.stops.empty() || !Inverse(out.toUser)) return nullptr;
        return std::make_shared<const ArtGradient>(std::move(out));
    }

    std::optional<std::size_t> Picture(const XmlElement& image) {
        const auto held = pictures_.find(&image);
        if (held != pictures_.end()) return held->second;
        std::optional<std::size_t>& index = pictures_[&image];
        const std::string* href = image.Attribute("href");
        const std::size_t comma = href ? href->find(',') : std::string::npos;
        if (!href || !href->starts_with("data:") || comma == std::string::npos || href->find(";base64") > comma) return Note("image of another file"), index;
        Glassier::Image picture = LoadImageBytes(Base64(std::string_view(*href).substr(comma + 1)), 0, nullptr);
        if (picture.width <= 0) return Note("image that does not read"), index;
        art_.pictures.push_back(std::move(picture));
        return index = art_.pictures.size() - 1;
    }

    // An image element's own box, and its picture's pixels to it.
    std::pair<std::size_t, Affine> Framed(const XmlElement& image, std::size_t picture) const {
        const double across = art_.pictures[picture].width, down = art_.pictures[picture].height;
        const double width = Number(image, "width", across, art_.box.width), height = Number(image, "height", down, art_.box.height), x = Number(image, "x", 0), y = Number(image, "y", 0);
        const std::string* fit = image.Attribute("preserveAspectRatio");
        if (fit && fit->starts_with("none")) return {picture, {width / across, 0, 0, height / down, x, y}};
        const double scale = fit && fit->find("slice") != std::string::npos ? std::max(width / across, height / down) : std::min(width / across, height / down);
        return {picture, {scale, 0, 0, scale, x + (width - across * scale) / 2, y + (height - down * scale) / 2}};
    }

    // A pattern of one picture, as design programs write one; any other is not drawn.
    std::shared_ptr<const ArtPattern> ReadPattern(const XmlElement& element, const Extent& box) {
        const double width = box.right - box.left, height = box.bottom - box.top;
        if (!(width > 0) || !(height > 0)) return nullptr;
        const XmlElement* image = nullptr;
        Affine content;
        for (const XmlElement& child : element.children) {
            const std::string* href = child.Attribute("href");
            image = child.name == "use" && href ? Referred(*href) : child.name == "image" ? &child : nullptr;
            if (const std::string* transform = child.Attribute("transform")) content = ReadTransform(*transform);
            if (image) break;
        }
        const std::optional<std::size_t> picture = image && image->name == "image" ? Picture(*image) : std::nullopt;
        if (!picture) return Note("pattern of something else than a picture"), nullptr;
        const std::string* units = element.Attribute("patternUnits");
        const bool user = units && *units == "userSpaceOnUse";
        const auto number = [&](std::string_view name, double whole) { return Number(element, name, 0, user ? whole : 1.0) * (user ? 1.0 : whole); };
        Affine cell{number("width", width), 0, 0, number("height", height), number("x", width) + (user ? 0 : box.left), number("y", height) + (user ? 0 : box.top)};
        const double cellWidth = cell.a, cellHeight = cell.d;
        if (const std::string* transform = element.Attribute("patternTransform")) cell = ReadTransform(*transform) * cell;
        const std::string* inside = element.Attribute("patternContentUnits");
        if (inside && *inside == "objectBoundingBox") content = Affine{width, 0, 0, height, 0, 0} * content;
        const std::optional<Affine> toCell = Inverse(cell), toPicture = Inverse(content * Framed(*image, *picture).second);
        if (!toCell || !toPicture) return nullptr;
        return std::make_shared<const ArtPattern>(ArtPattern{*toCell, *toPicture * Affine{cellWidth, 0, 0, cellHeight, 0, 0}, *picture});
    }

    ArtPaint ReadPaint(const std::string& text, double opacity, const Extent& box, const Style& style) {
        ArtPaint out;
        if (text == "none") return out;
        if (Trimmed(text).starts_with("url(")) {
            if (const XmlElement* element = Referred(text)) {
                if (element->name == "pattern") out.pattern = ReadPattern(*element, box);
                else out.gradient = ReadGradient(*element, box, opacity, style);
                if (out.pattern) return out.kind = ArtPaint::Kind::Pattern, out.color.a = static_cast<float>(opacity), out;
                if (out.gradient) return out.kind = ArtPaint::Kind::Gradient, out;
            } else {
                Note("paint that is not in the drawing");
            }
            return out;
        }
        const std::optional<Color> color = ReadColor(text, style);
        if (!color) return Note("colour " + text), out;
        out.kind = ArtPaint::Kind::Solid, out.color = *color;
        out.color.a *= static_cast<float>(opacity);
        return out;
    }

    Style Inside(const XmlElement& element, Style style) const {
        const auto text = [&](std::string_view name, std::string& held) {
            if (std::optional<std::string> said = Said(element, name); said && *said != "inherit") held = std::move(*said);
        };
        text("fill", style.fill), text("stroke", style.stroke), text("color", style.color);
        style.fillOpacity = Share(Said(element, "fill-opacity"), style.fillOpacity), style.strokeOpacity = Share(Said(element, "stroke-opacity"), style.strokeOpacity);
        if (const auto said = Said(element, "fill-rule")) style.evenOdd = *said == "evenodd";
        if (const auto said = Said(element, "clip-rule")) style.clipEvenOdd = *said == "evenodd";
        if (const auto said = Said(element, "visibility")) style.hidden = *said != "visible";
        if (const auto said = Said(element, "stroke-width")) style.line.width = Length(*said, std::hypot(art_.box.width, art_.box.height) / std::numbers::sqrt2).value_or(style.line.width);
        if (const auto said = Said(element, "stroke-miterlimit")) style.line.miterLimit = Length(*said, 1).value_or(style.line.miterLimit);
        if (const auto said = Said(element, "stroke-linecap")) style.line.cap = *said == "round" ? ArtStroke::Cap::Round : *said == "square" ? ArtStroke::Cap::Square : ArtStroke::Cap::Butt;
        if (const auto said = Said(element, "stroke-linejoin")) style.line.join = *said == "round" ? ArtStroke::Join::Round : *said == "bevel" ? ArtStroke::Join::Bevel : ArtStroke::Join::Miter;
        if (const auto said = Said(element, "stroke-dashoffset")) style.line.dashPhase = Length(*said, 1).value_or(0);
        if (const auto said = Said(element, "stroke-dasharray")) {
            style.line.dash = Numbers{*said}.All();
            if (std::ranges::any_of(style.line.dash, [](double length) { return length < 0; }) || std::ranges::all_of(style.line.dash, [](double length) { return length == 0; })) style.line.dash.clear();
        }
        return style;
    }

    // A shape's outline; none of another element.
    std::optional<ArtPath> Outlined(const XmlElement& element) const {
        using Kind = Material::PathSegment::Kind;
        const double across = art_.box.width, down = art_.box.height, both = std::hypot(across, down) / std::numbers::sqrt2;
        const auto ellipse = [](double cx, double cy, double rx, double ry) {
            ArtPath out;
            if (!(rx > 0) || !(ry > 0)) return out;
            out.push_back({{{Kind::Move, {{cx + rx, cy}, {}, {}}}}, true});
            for (const Point to : {Point{cx, cy + ry}, Point{cx - rx, cy}, Point{cx, cy - ry}, Point{cx + rx, cy}}) {
                const auto& last = out[0].segments.back();
                const Point from = last.kind == Kind::Cubic ? last.p[2] : last.p[0];
                AddArc(out[0].segments, from, rx, ry, 0, false, true, to);
            }
            return out;
        };
        if (element.name == "path") {
            const std::string* text = element.Attribute("d");
            return text ? ReadPath(*text) : ArtPath{};
        }
        if (element.name == "circle") return ellipse(Number(element, "cx", 0, across), Number(element, "cy", 0, down), Number(element, "r", 0, both), Number(element, "r", 0, both));
        if (element.name == "ellipse") return ellipse(Number(element, "cx", 0, across), Number(element, "cy", 0, down), Number(element, "rx", 0, across), Number(element, "ry", 0, down));
        if (element.name == "line") {
            return ArtPath{{{{Kind::Move, {{Number(element, "x1", 0, across), Number(element, "y1", 0, down)}, {}, {}}}, {Kind::Line, {{Number(element, "x2", 0, across), Number(element, "y2", 0, down)}, {}, {}}}}, false}};
        }
        if (element.name == "polyline" || element.name == "polygon") {
            const std::string* text = element.Attribute("points");
            const std::vector<double> v = text ? Numbers{*text}.All() : std::vector<double>{};
            ArtPath out;
            for (std::size_t i = 0; i + 1 < v.size(); i += 2) {
                if (out.empty()) out.push_back({{{Kind::Move, {{v[0], v[1]}, {}, {}}}}, element.name == "polygon"});
                else out[0].segments.push_back({Kind::Line, {{v[i], v[i + 1]}, {}, {}}});
            }
            return out;
        }
        if (element.name == "rect") {
            const double x = Number(element, "x", 0, across), y = Number(element, "y", 0, down), width = Number(element, "width", 0, across), height = Number(element, "height", 0, down);
            if (!(width > 0) || !(height > 0)) return ArtPath{};
            double rx = Number(element, "rx", -1, across), ry = Number(element, "ry", -1, down);
            if (rx < 0) rx = ry;
            if (ry < 0) ry = rx;
            rx = std::clamp(rx, 0.0, width / 2), ry = std::clamp(ry, 0.0, height / 2);
            ArtSubpath out{{{Kind::Move, {{x + rx, y}, {}, {}}}}, true};
            const auto side = [&](Point to, Point corner) {
                out.segments.push_back({Kind::Line, {to, {}, {}}});
                if (rx > 0 && ry > 0) AddArc(out.segments, to, rx, ry, 0, false, true, corner);
            };
            side({x + width - rx, y}, {x + width, y + ry}), side({x + width, y + height - ry}, {x + width - rx, y + height});
            side({x + rx, y + height}, {x, y + height - ry}), side({x, y + ry}, {x + rx, y});
            return ArtPath{std::move(out)};
        }
        return std::nullopt;
    }

    // A clip, a mask or a filter's rectangle, in the drawing's units.
    std::optional<std::array<Point, 2>> Region(const XmlElement& element, std::string_view units, const ArtNode& node, const Affine& place, bool given) const {
        if (given && !element.Attribute("width")) return std::nullopt;
        const std::string* said = element.Attribute(units);
        Extent own;
        AddExtent(own, node, Inverse(place).value_or(Affine{}), false);
        if (own.Empty()) return std::nullopt;
        const bool user = said && *said == "userSpaceOnUse";
        const double width = user ? art_.box.width : own.right - own.left, height = user ? art_.box.height : own.bottom - own.top;
        const auto number = [&](std::string_view name, double otherwise, double whole) {
            const std::string* text = element.Attribute(name);
            return text ? Length(*text, user ? whole : 1.0).value_or(otherwise) * (user ? 1.0 : whole) : otherwise * whole;
        };
        const double x = number("x", -0.1, width) + (user ? 0 : own.left), y = number("y", -0.1, height) + (user ? 0 : own.top), w = number("width", 1.2, width), h = number("height", 1.2, height);
        Extent placed;
        for (const Point corner : {Point{x, y}, Point{x + w, y}, Point{x, y + h}, Point{x + w, y + h}}) placed.Add(place(corner));
        return std::array{Point{placed.left, placed.top}, Point{placed.right, placed.bottom}};
    }

    Affine OfBox(const XmlElement& element, std::string_view units, const ArtNode& node, const Affine& place) const {
        const std::string* said = element.Attribute(units);
        if (!said || *said != "objectBoundingBox") return place;
        Extent own;
        AddExtent(own, node, Inverse(place).value_or(Affine{}), false);
        return own.Empty() ? place : place * Affine{own.right - own.left, 0, 0, own.bottom - own.top, own.left, own.top};
    }

    std::shared_ptr<const ArtMask> ReadClip(const XmlElement& element, const ArtNode& node, const Affine& place, int depth) {
        ArtMask out;
        Affine inside = OfBox(element, "clipPathUnits", node, place);
        if (const std::string* transform = element.Attribute("transform")) inside = inside * ReadTransform(*transform);
        for (const XmlElement& child : element.children) Clipping(child, inside, Inside(element, {}), out.nodes, depth + 1);
        return std::make_shared<const ArtMask>(std::move(out));
    }

    // What a clip's element covers, whatever it is painted with.
    void Clipping(const XmlElement& element, Affine place, const Style& outer, std::vector<ArtNode>& out, int depth) {
        if (depth > kDeepestReference) return;
        const Style style = Inside(element, outer);
        if (const std::string* transform = element.Attribute("transform")) place = place * ReadTransform(*transform);
        if (element.name == "use") {
            const std::string* href = element.Attribute("href");
            if (const XmlElement* other = href ? Referred(*href) : nullptr) Clipping(*other, place * Affine{1, 0, 0, 1, Number(element, "x", 0), Number(element, "y", 0)}, style, out, depth + 1);
            return;
        }
        std::optional<ArtPath> path = Outlined(element);
        if (!path || style.hidden) return;
        ArtNode node;
        node.place = place, node.path = std::move(*path), node.evenOdd = style.clipEvenOdd;
        node.fill.kind = ArtPaint::Kind::Solid, node.fill.color = {1, 1, 1, 1};
        if (const auto said = Said(element, "clip-path"))
            if (const XmlElement* other = Referred(*said)) node.clip = ReadClip(*other, node, place, depth + 1);
        out.push_back(std::move(node));
    }

    std::shared_ptr<const ArtMask> ReadMask(const XmlElement& element, const ArtNode& node, const Affine& place, int depth) {
        ArtMask out;
        out.luminance = Said(element, "mask-type").value_or("luminance") != "alpha";
        out.region = Region(element, "maskUnits", node, place, false);
        Children(element, OfBox(element, "maskContentUnits", node, place), Inside(element, {}), out.nodes, depth + 1);
        return std::make_shared<const ArtMask>(std::move(out));
    }

    std::shared_ptr<const ArtFilter> ReadFilter(const XmlElement& element, const ArtNode& node, const Affine& place) {
        using Kind = ArtFilter::Step::Kind;
        ArtFilter out;
        std::map<std::string, int> named{{"SourceGraphic", 0}, {"SourceAlpha", 1}};
        int last = 0;
        const double scale = std::sqrt(std::abs(place.Determinant()));
        for (const XmlElement& child : element.children) {
            ArtFilter::Step step;
            const auto input = [&](std::string_view name) {
                const std::string* text = child.Attribute(name);
                if (!text || text->empty()) return last;
                const auto found = named.find(*text);
                return found == named.end() ? -1 : found->second;
            };
            if (child.name == "feFlood") {
                step.kind = Kind::Flood;
                step.color = ReadColor(Said(child, "flood-color").value_or("black"), {}).value_or(Color{0, 0, 0, 1});
                step.color.a *= static_cast<float>(Share(Said(child, "flood-opacity"), 1.0));
            } else if (child.name == "feBlend" && (!child.Attribute("mode") || *child.Attribute("mode") == "normal")) {
                step.kind = Kind::Over, step.in = input("in"), step.under = input("in2");
            } else if (child.name == "feGaussianBlur") {
                const std::string* deviation = child.Attribute("stdDeviation");
                // The first number for both ways, and no more than a hundred (CoreSVG).
                step.kind = Kind::Blur, step.in = input("in"), step.deviation = std::min(deviation ? Numbers{*deviation}.Next().value_or(0) : 0.0, 100.0) * scale;
            } else if (child.name.starts_with("fe")) {
                return Note("filter with " + child.name), nullptr;
            } else {
                continue;
            }
            out.steps.push_back(step);
            last = static_cast<int>(out.steps.size()) + 1;
            if (const std::string* result = child.Attribute("result")) named[*result] = last;
        }
        const std::string* units = element.Attribute("filterUnits");
        if (units && *units == "userSpaceOnUse") out.region = Region(element, "filterUnits", node, place, true);
        return std::make_shared<const ArtFilter>(std::move(out));
    }

    void Children(const XmlElement& element, const Affine& place, const Style& style, std::vector<ArtNode>& out, int depth) {
        for (const XmlElement& child : element.children) Element(child, place, style, out, depth);
    }

    void Element(const XmlElement& element, Affine place, const Style& outer, std::vector<ArtNode>& out, int depth) {
        static const std::set<std::string_view> kSilent{"defs", "style", "title", "desc", "metadata", "clipPath", "mask", "filter", "linearGradient", "radialGradient", "pattern", "symbol", "namedview", "script"};
        if (depth > kDeepestReference * 4 || kSilent.contains(element.name)) return;
        if (Said(element, "display").value_or("") == "none") return;
        const Style style = Inside(element, outer);
        if (const std::string* transform = element.Attribute("transform")) place = place * ReadTransform(*transform);
        ArtNode node;
        node.place = place, node.opacity = Share(Said(element, "opacity"), 1.0);
        if (std::optional<ArtPath> path = Outlined(element)) {
            if (style.hidden) return;
            node.path = std::move(*path), node.evenOdd = style.evenOdd, node.stroke = style.line;
            Extent box;
            AddExtent(box, node, Inverse(place).value_or(Affine{}), false);
            if (box.Empty()) return;
            node.fill = ReadPaint(style.fill, style.fillOpacity, box, style);
            if (style.line.width > 0) node.strokeFill = ReadPaint(style.stroke, style.strokeOpacity, box, style);
        } else if (element.name == "g" || element.name == "a" || element.name == "svg" || element.name == "switch") {
            if (element.name == "svg") {
                const double x = Number(element, "x", 0, art_.box.width), y = Number(element, "y", 0, art_.box.height);
                place = place * Affine{1, 0, 0, 1, x, y};
                const std::string* box = element.Attribute("viewBox");
                const std::vector<double> v = box ? Numbers{*box}.All() : std::vector<double>{};
                if (v.size() == 4 && v[2] > 0 && v[3] > 0) {
                    const double width = Number(element, "width", v[2], art_.box.width), height = Number(element, "height", v[3], art_.box.height), scale = std::min(width / v[2], height / v[3]);
                    place = place * Affine{scale, 0, 0, scale, (width - v[2] * scale) / 2 - v[0] * scale, (height - v[3] * scale) / 2 - v[1] * scale};
                }
            }
            Children(element, place, style, node.children, depth + 1);
        } else if (element.name == "use") {
            const std::string* href = element.Attribute("href");
            const XmlElement* other = href ? Referred(*href) : nullptr;
            if (!other || depth > kDeepestReference) return;
            const Affine moved = place * Affine{1, 0, 0, 1, Number(element, "x", 0, art_.box.width), Number(element, "y", 0, art_.box.height)};
            if (other->name == "symbol") Children(*other, moved, Inside(*other, style), node.children, depth + 1);
            else Element(*other, moved, style, node.children, depth + 1);
        } else if (element.name == "image") {
            const std::optional<std::size_t> picture = Picture(element);
            if (!picture || style.hidden) return;
            node.picture = picture, node.place = place * Framed(element, *picture).second;
            node.pictureSize = {static_cast<double>(art_.pictures[*picture].width), static_cast<double>(art_.pictures[*picture].height)};
        } else {
            return Note(element.name);
        }
        if (node.path.empty() && node.children.empty() && !node.picture) return;
        const auto refers = [&](std::string_view property) -> const XmlElement* {
            const std::optional<std::string> said = Said(element, property);
            return said && *said != "none" ? Referred(*said) : nullptr;
        };
        if (const XmlElement* other = refers("clip-path"); other && depth < kDeepestReference) node.clip = ReadClip(*other, node, place, depth);
        if (const XmlElement* other = refers("mask"); other && depth < kDeepestReference) node.mask = ReadMask(*other, node, place, depth);
        if (const XmlElement* other = refers("filter")) node.filter = ReadFilter(*other, node, place);
        out.push_back(std::move(node));
    }
};

} // namespace

//@own: two transforms as one
Affine operator*(const Affine& o, const Affine& i) {
    return {o.a * i.a + o.c * i.b, o.b * i.a + o.d * i.b, o.a * i.c + o.c * i.d, o.b * i.c + o.d * i.d, o.a * i.e + o.c * i.f + o.e, o.b * i.e + o.d * i.f + o.f};
}

//@own: the way back, none when everything falls on a line
std::optional<Affine> Inverse(const Affine& t) {
    const double k = t.Determinant();
    if (!(std::abs(k) > 1e-18)) return std::nullopt;
    return Affine{t.d / k, -t.b / k, -t.c / k, t.a / k, (t.c * t.f - t.d * t.e) / k, (t.b * t.e - t.a * t.f) / k};
}

//@own: the extent grown to a point
void Extent::Add(Point p) { left = std::min(left, p.x), top = std::min(top, p.y), right = std::max(right, p.x), bottom = std::max(bottom, p.y); }

//@own: the box of a tree's outlines, the curves taken where they turn
void AddExtent(Extent& extent, const ArtNode& node, const Affine& to, bool painted) {
    if (painted && !(node.opacity > 0)) return;
    const Affine place = to * node.place;
    const auto shows = [](const ArtPaint& paint) { return paint.kind != ArtPaint::Kind::None && (paint.kind != ArtPaint::Kind::Solid || paint.color.a > 0); };
    if (!painted || shows(node.fill) || shows(node.strokeFill))
        for (const ArtSubpath& subpath : node.path) {
            Point at{};
            for (const Material::PathSegment& segment : subpath.segments) {
                if (segment.kind != Material::PathSegment::Kind::Cubic) {
                    extent.Add(at = place(segment.p[0]));
                    continue;
                }
                const Point p = place(segment.p[0]), q = place(segment.p[1]), end = place(segment.p[2]);
                const auto turns = [&](double p0, double p1, double p2, double p3) {
                    const double a = -p0 + 3 * p1 - 3 * p2 + p3, b = 2 * (p0 - 2 * p1 + p2), c = p1 - p0, root = b * b - 4 * a * c;
                    const auto take = [&](double t) {
                        if (!(t > 0 && t < 1)) return;
                        const double u = 1 - t, w0 = u * u * u, w1 = 3 * u * u * t, w2 = 3 * u * t * t, w3 = t * t * t;
                        extent.Add({w0 * at.x + w1 * p.x + w2 * q.x + w3 * end.x, w0 * at.y + w1 * p.y + w2 * q.y + w3 * end.y});
                    };
                    if (std::abs(a) < 1e-12) {
                        if (b != 0) take(-c / b);
                    } else if (root >= 0) {
                        take((-b + std::sqrt(root)) / (2 * a)), take((-b - std::sqrt(root)) / (2 * a));
                    }
                };
                turns(at.x, p.x, q.x, end.x), turns(at.y, p.y, q.y, end.y);
                extent.Add(at = end);
            }
        }
    if (painted && shows(node.strokeFill))
        for (const std::array<float, 4>& line : StrokedOutline(node.path, node.stroke, place)) extent.Add({line[0], line[1]}), extent.Add({line[2], line[3]});
    if (node.picture)
        for (const Point corner : {Point{0, 0}, Point{node.pictureSize.width, 0}, Point{0, node.pictureSize.height}, Point{node.pictureSize.width, node.pictureSize.height}}) extent.Add(place(corner));
    for (const ArtNode& child : node.children) AddExtent(extent, child, to, painted);
}

//@own: the drawing of an SVG document
std::unique_ptr<VectorArt> ReadSvg(std::string_view text, bool displayP3, std::string* error) {
    const auto fails = [&](const char* why) {
        if (error) *error = why;
        return nullptr;
    };
    const std::unique_ptr<XmlElement> root = ReadXml(text);
    if (!root || root->name != "svg") return fails("The file is not an SVG drawing");
    auto art = std::make_unique<VectorArt>();
    const std::string *box = root->Attribute("viewBox"), *width = root->Attribute("width"), *height = root->Attribute("height");
    if (const std::vector<double> v = box ? Numbers{*box}.All() : std::vector<double>{}; v.size() == 4) art->box = {v[0], v[1], v[2], v[3]};
    else if (width && height) art->box = {0, 0, Length(*width, 0).value_or(0), Length(*height, 0).value_or(0)};
    if (!(art->box.width > 0) || !(art->box.height > 0)) return fails("The drawing has no size");
    Builder(*art, displayP3).Read(*root);
    return art;
}

} // namespace Glassier::Icon
