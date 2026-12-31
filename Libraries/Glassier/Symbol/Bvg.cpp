#include "Symbol/Bvg.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace Glassier::Symbol::Bvg {

namespace {

//@re D CoreUI CSIBVGPredefinedStrings
constexpr const char* PredefinedStrings[89] = {
    "svg", "g", "viewBox", "path", "rect", "circle", "ellipse", "line", "polyline", "polygon", "width", "height", "x", "y",
    "cx", "cy", "r", "rx", "ry", "fill", "opacity", "transform", "d", "points", "id", "class", "x1", "y1", "x2", "y2",
    "none", "0", "1", "0.0", "-sfsymbols-motion-group", "-sfsymbols-variable-threshold", "-sfsymbols-layer-tags",
    "-sfsymbols-always-rotates", "-sfsymbols-draw-reverses-motion-groups", "-sfsymbols-variable-value-mode",
    "-sfsymbols-vc-continuous", "-sfsymbols-always-pulses", "-sfsymbols-clear-behind", "-sfsymbols-fill-action",
    "-sfsymbols-indices", "-sfsymbols-variable-draw", "-sfsymbols-clipstroke-attachments", "-sfsymbols-wiggle-style",
    "-sfsymbols-rotates-clockwise", "color", "draw", "erase", ".defaults", "true", "false", "primary", "secondary",
    "tertiary", "multicolor", "hierarchical", "monochrome", "data-clipstroke-keyframes", "LayerTree", "s", "ra", "da",
    "black", "controlAccentColor", "knockout",
    "labelColor", "secondaryLabelColor", "tertiaryLabelColor", "quaternaryLabelColor",
    "blue", "brown", "cyan", "gray", "green", "indigo", "mint", "orange", "pink", "purple", "red", "teal", "yellow",
    "tintColor", "white", "custom"};

//@re D CoreUI CSIBVGCSSClassPrefixesCStr
constexpr const char* ClassPrefixes[4] = {".monochrome-", ".multicolor-", ".hierarchical-", ".shapeGroupLayer-"};

//@re D CoreUI kIntegerLargeBits
constexpr unsigned IntegerLargeBits[4] = {8, 10, 12, 14};
//@re D CoreUI kIntegerSmallBits
constexpr unsigned IntegerSmallBits[4] = {4, 6, 8, 10};
//@re D CoreUI integerWidths
constexpr unsigned IntegerWidths[4] = {4, 8, 12, 32};
//@re D CoreUI halfNibbleDecimalWidths
constexpr unsigned HalfNibbleDecimalWidths[4] = {10, 14, 26, 38};
//@re D CoreUI decimalWidths
constexpr unsigned DecimalWidths[4] = {12, 16, 28, 40};
//@re D CoreUI exponentWidths
constexpr unsigned ExponentWidths[2] = {8, 12};

//@own: where and why a decode stopped
struct Failure {
    std::string text;
};

//@own: 10 to the power x, exact from the table up to 20 and exp10 above it as the decoder does
double PowerOfTen(unsigned x) {
    //@re D CoreUI kPowersOf10
    static const double powers[21] = {1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10,
                                      1e11, 1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20};
    return x <= 20 ? powers[x] : std::pow(10.0, static_cast<double>(x));
}

//@re D CoreUI countDigits
unsigned CountDigits(std::uint64_t value) {
    unsigned digits = 1;
    std::uint64_t limit = 10;
    while (digits < 12 && value >= limit) {
        ++digits;
        limit *= 10;
    }
    return digits;
}

//@re D CoreUI CSIBVGNibbleReader
class NibbleReader {
public:
    NibbleReader(const std::uint8_t* data, std::size_t length) : data_(data), length_(length) {}

    std::size_t Position() const { return position_; }
    std::size_t Length() const { return length_; }
    bool Half() const { return half_; }
    bool AtEnd() const { return position_ >= length_; }

    //@re D CoreUI CSIBVGNibbleReader::readNibble
    bool ReadNibble(std::uint8_t* value) {
        if (position_ >= length_) return false;
        const std::uint8_t byte = data_[position_];
        *value = half_ ? (byte & 0x0f) : (byte >> 4);
        if (half_) ++position_;
        half_ = !half_;
        return true;
    }

    //@re D CoreUI CSIBVGNibbleReader::readByte
    bool ReadByte(std::uint8_t* value) {
        if (!half_) {
            if (position_ >= length_) return false;
            *value = data_[position_++];
            return true;
        }
        if (position_ + 1 >= length_) return false;
        *value = static_cast<std::uint8_t>(((data_[position_] << 4) | (data_[position_ + 1] >> 4)) & 0xff);
        ++position_;
        return true;
    }

    //@re D CoreUI CSIBVGNibbleReader::readValue
    bool ReadValue(unsigned nibbles, std::uint64_t* value) {
        *value = 0;
        if (nibbles == 0) return true;
        if (nibbles == 1) {
            std::uint8_t nibble{};
            if (!ReadNibble(&nibble)) return false;
            *value = nibble;
            return true;
        }
        if (nibbles == 2) {
            std::uint8_t byte{};
            if (!ReadByte(&byte)) return false;
            *value = byte;
            return true;
        }
        for (unsigned i = 0; i < nibbles; ++i) {
            std::uint8_t nibble{};
            if (!ReadNibble(&nibble)) return false;
            *value = (*value << 4) | nibble;
        }
        return true;
    }

private:
    const std::uint8_t* data_;
    std::size_t length_;
    std::size_t position_ = 0;
    bool half_ = false;
};

//@re D CoreUI decodeGenericValue
bool DecodeGenericValue(NibbleReader& reader, unsigned type, double* result) {
    std::uint8_t n{};
    if (!reader.ReadNibble(&n)) return false;
    double d{};
    if (type == 0) {
        d = n & 7;
    } else {
        const unsigned width = IntegerWidths[(n >> 1) & 3];
        std::uint64_t low{};
        if (!reader.ReadValue(width / 4, &low)) return false;
        d = static_cast<double>((static_cast<std::uint64_t>(n & 1) << width) | low);
    }
    if (!(n & 8)) {
        *result = d;
        return true;
    }
    std::uint8_t f{};
    if (!reader.ReadNibble(&f)) return false;
    if (!(f & 4)) {
        std::uint8_t g{};
        if (!reader.ReadNibble(&g)) return false;
        const unsigned s = f & 3;
        std::uint64_t frac = 0;
        unsigned zeros = 0;
        if (s == 0) {
            frac = g;
        } else if (s == 2) {
            const unsigned width = DecimalWidths[g & 3];
            if (!reader.ReadValue(width / 4, &frac)) return false;
            zeros = (g >> 2) & 3;
        } else {
            // s = 1 takes its width and top bits from g; s = 3 from the nibble h that follows g, and g is the zero count.
            std::uint8_t h = g;
            if (s == 3) {
                if (!reader.ReadNibble(&h)) return false;
                zeros = g;
            }
            const unsigned width = HalfNibbleDecimalWidths[(h >> 2) & 3] - 2;
            std::uint64_t low{};
            if (!reader.ReadValue(width / 4, &low)) return false;
            frac = low | (static_cast<std::uint64_t>(h & 3) << width);
        }
        if (frac != 0) d += static_cast<double>(frac) / PowerOfTen(CountDigits(frac) + zeros);
        if (!(f & 8)) {
            *result = d;
            return true;
        }
    }
    std::uint8_t e{};
    if (!reader.ReadNibble(&e) || !(e & 4)) return false;
    std::uint64_t exponent{};
    if (!reader.ReadValue(ExponentWidths[e & 1] / 4, &exponent)) return false;
    d = (e & 2) ? d / PowerOfTen(static_cast<unsigned>(exponent)) : d * PowerOfTen(static_cast<unsigned>(exponent));
    *result = d;
    return true;
}

// Reads `groups` groups of pairs from the flag byte `flag` on, appending x and y of every pair.
//@re D CoreUI ReadState::consumeFlag
bool ReadGroups(NibbleReader& reader, std::uint64_t groups, std::uint8_t flag, unsigned type, bool integerMode,
                std::vector<double>* out) {
    while (groups != 0 && !reader.AtEnd()) {
        if (flag & 4) {
            std::uint8_t nibble{};
            if (!reader.ReadNibble(&nibble) || nibble > 3) return false;
            type = nibble;
        }
        std::uint64_t pairs{};
        if (flag & 8) {
            pairs = static_cast<std::uint64_t>(flag >> 4) + 1;
        } else if (!reader.ReadValue(flag >> 4, &pairs)) {
            return false;
        }
        --groups;
        const double xScale = (flag & 2) ? -1.0 : 1.0;
        const double yScale = (flag & 1) ? -1.0 : 1.0;
        for (std::uint64_t i = 0; i < pairs && !reader.AtEnd(); ++i) {
            double x{}, y{};
            if (integerMode) {
                // The peeked nibble's top two bits choose the widths; they are not part of the value.
                NibbleReader peek = reader;
                std::uint8_t p{};
                if (!peek.ReadNibble(&p)) return false;
                const unsigned widthX = (p & 8) ? IntegerLargeBits[type] : IntegerSmallBits[type];
                const unsigned widthY = (p & 4) ? IntegerLargeBits[type] : IntegerSmallBits[type];
                std::uint64_t v{};
                if (!reader.ReadValue((widthX + widthY) >> 2, &v)) return false;
                x = static_cast<double>((v >> (widthY - 1)) & ((1ull << (widthX - 1)) - 1));
                y = static_cast<double>(v & ((1ull << (widthY - 1)) - 1));
            } else if (!DecodeGenericValue(reader, type, &x) || !DecodeGenericValue(reader, type, &y)) {
                return false;
            }
            out->push_back(x != 0 ? x * xScale : 0.0);
            out->push_back(y != 0 ? y * yScale : 0.0);
        }
        if (groups != 0 && !reader.ReadByte(&flag)) return false;
    }
    return true;
}

//@own: a decoder failure with the reader position
bool Fail(std::string* error, const NibbleReader& reader, const std::string& reason) {
    if (error != nullptr) {
        *error = reason + " (stream byte " + std::to_string(reader.Position()) + (reader.Half() ? ", low nibble)" : ")");
    }
    return false;
}

//@own: one command as the decoder lists it, before the relative coordinates are resolved
struct RawCommand {
    char letter{};  // upper case SVG letter
    bool relative{};
    std::vector<double> values;
};

//@own: the number of values one segment of the command takes
unsigned SegmentArity(char letter) {
    switch (letter) {
        case 'M': case 'L': case 'T': return 2;
        case 'C': return 6;
        case 'S': case 'Q': return 4;
        case 'H': case 'V': return 1;
        default: return 0;
    }
}

} // namespace

//@re D CoreUI CSIBVGNumericListDecoder::createDecodedString
bool DecodeNumericList(const std::uint8_t* data, std::size_t length, std::vector<double>* values, std::string* error) {
    NibbleReader reader(data, length);
    std::uint8_t version{}, header{}, flag{};
    if (!reader.ReadByte(&version) || version != 0) return Fail(error, reader, "numeric list: version is not 0");
    if (!reader.ReadByte(&header)) return Fail(error, reader, "numeric list: no header");
    std::uint64_t groups{};
    if (header & 0x40) {
        groups = header & 0x1f;
    } else if (!reader.ReadValue(header & 3, &groups)) {
        return Fail(error, reader, "numeric list: no group count");
    }
    if (groups == 0) return Fail(error, reader, "numeric list: zero groups");
    if (!reader.ReadByte(&flag)) return Fail(error, reader, "numeric list: no flag byte");
    values->clear();
    if (!ReadGroups(reader, groups, flag, 0, (header & 0x80) != 0, values)) {
        return Fail(error, reader, "numeric list: a group does not decode");
    }
    if ((header & 0x20) && !values->empty()) values->pop_back();
    return true;
}

//@re D CoreUI CSIBVGPathDecoder::createDecodedPath
bool DecodePath(const std::uint8_t* data, std::size_t length, std::vector<PathCommand>* commands, std::string* error) {
    NibbleReader reader(data, length);
    std::uint8_t version{};
    std::uint64_t first{}, second{};
    if (!reader.ReadByte(&version) || version != 0) return Fail(error, reader, "path: version is not 0");
    // The first header value is stored and never read; the second only sizes a reserve.
    if (!reader.ReadValue(4, &first) || !reader.ReadValue(4, &second)) return Fail(error, reader, "path: no header");

    std::vector<RawCommand> raw;
    bool movePending = true;
    while (!reader.AtEnd()) {
        std::uint8_t c{};
        // A lone padding nibble after the last command cannot fill a byte; Apple ends the path there.
        if (!reader.ReadByte(&c)) break;
        if (c > 0xef) return Fail(error, reader, "path: command byte above 0xef");
        const unsigned high = c >> 4;
        RawCommand command;
        if (high == 7) {
            command.letter = 'Z';
            raw.push_back(command);
            movePending = true;
            continue;
        }
        const unsigned low = c & 15;
        const unsigned n = low & 3;
        const bool dropLast = (low & 4) != 0;
        const bool integerMode = (low & 8) != 0;
        std::uint64_t repeat = 1;
        std::uint8_t flag{};
        unsigned type = 0;
        if (n != 0) {
            if (!reader.ReadValue(n, &repeat) || !reader.ReadByte(&flag)) return Fail(error, reader, "path: no repeat count");
        } else {
            std::uint8_t q{};
            if (!reader.ReadNibble(&q)) return Fail(error, reader, "path: no type nibble");
            type = q & 3;
            flag = static_cast<std::uint8_t>(8 | ((q >> 2) & 3));
        }
        constexpr char Letters[7] = {'L', 'C', 'S', 'Q', 'T', 'H', 'V'};
        const unsigned index = high >= 8 ? high - 8 : high;
        if (index > 6) return Fail(error, reader, "path: command nibble F");
        command.letter = Letters[index];
        command.relative = high >= 8;
        if (command.letter == 'L' && movePending) command.letter = 'M';
        if (!ReadGroups(reader, repeat, flag, type, integerMode, &command.values)) {
            return Fail(error, reader, std::string("path: the values of command ") + command.letter + " do not decode");
        }
        if (dropLast && !command.values.empty()) command.values.pop_back();
        raw.push_back(std::move(command));
        movePending = false;
    }

    // Resolve relative coordinates against the current point and split each run into segments.
    commands->clear();
    double currentX = 0, currentY = 0, startX = 0, startY = 0;
    for (const RawCommand& command : raw) {
        if (command.letter == 'Z') {
            commands->push_back({'Z', {}});
            currentX = startX;
            currentY = startY;
            continue;
        }
        const unsigned arity = SegmentArity(command.letter);
        if (command.values.empty() || command.values.size() % arity != 0) {
            return Fail(error, reader, std::string("path: command ") + command.letter + " has " +
                                           std::to_string(command.values.size()) + " values");
        }
        // A move of more than one pair: CoreSVG's CGSVGPathCreateCGPath (0x193b617f4) walks M and m two values at a time,
        // CGPathMoveToPoint for the first pair and CGPathAddLineToPoint for every later one, each pair of m added to the point
        // the previous pair reached; the subpath starts at the first pair.
        for (std::size_t at = 0; at < command.values.size(); at += arity) {
            PathCommand out;
            out.letter = command.letter == 'M' && at != 0 ? 'L' : command.letter;
            for (unsigned k = 0; k < arity; ++k) {
                double value = command.values[at + k];
                if (command.relative) {
                    if (command.letter == 'H') value += currentX;
                    else if (command.letter == 'V') value += currentY;
                    else value += (k % 2 == 0) ? currentX : currentY;
                }
                out.values.push_back(value);
            }
            if (command.letter == 'H') {
                currentX = out.values[0];
            } else if (command.letter == 'V') {
                currentY = out.values[0];
            } else {
                currentX = out.values[arity - 2];
                currentY = out.values[arity - 1];
            }
            if (out.letter == 'M') {
                startX = currentX;
                startY = currentY;
            }
            commands->push_back(std::move(out));
        }
    }
    return true;
}

namespace {

//@own: the strings, styles and nodes of one BVG file, by the offsets in its header
class Document {
public:
    explicit Document(std::span<const std::uint8_t> file) : file_(file) {}

    //@re D CoreUI CSIBVGLayout::DocumentData::svgDocument
    bool Open(std::string* error) {
        if (file_.size() < 11 || std::memcmp(file_.data(), "BVG ", 4) != 0) return Reject(error, 0, "not a BVG file");
        if (file_[4] != 1) return Reject(error, 4, "version is not 1");
        if (file_[5] != 0x12 && file_[5] != 0x11) return Reject(error, 5, "only types 0x11 and 0x12 (u8 string index, u8 or u16 offset) are read");
        width_ = file_[5] & 0xf;
        nodeArea_ = Offset(6);
        styleData_ = Offset(6 + width_);
        const std::size_t strings = 6 + 2 * width_, count = file_[strings];
        if (strings + 1 + (count + 1) * width_ > file_.size()) return Reject(error, strings + 1, "string table beyond the file");
        for (std::size_t i = 0; i <= count; ++i) stringOffsets_.push_back(Offset(strings + 1 + i * width_));
        if (nodeArea_ >= file_.size() || styleData_ >= file_.size()) return Reject(error, 6, "areas beyond the file");
        return true;
    }

    //@own: the bytes of document string k, or false when it is out of the file
    bool DocumentString(std::size_t k, const std::uint8_t** data, std::size_t* length) const {
        if (k + 1 >= stringOffsets_.size()) return false;
        const std::size_t begin = stringOffsets_[k], end = stringOffsets_[k + 1];
        if (begin > end || end > file_.size()) return false;
        *data = file_.data() + begin;
        *length = end - begin;
        return true;
    }

    //@own: a string index as text: predefined below 89, a document string from 89 on
    bool Text(std::size_t index, std::string* text) const {
        if (index < 89) {
            if (PredefinedStrings[index] == nullptr) return false;
            *text = PredefinedStrings[index];
            return true;
        }
        const std::uint8_t* data{};
        std::size_t length{};
        if (!DocumentString(index - 89, &data, &length)) return false;
        *text = std::string(reinterpret_cast<const char*>(data), length);
        return true;
    }

    //@re D CoreUI StyleData::addStylesToSVGDocument
    bool ClassName(std::size_t index, std::string* name) const {
        const std::size_t count = file_[styleData_];
        if (index >= count) return false;
        const std::size_t at = styleData_ + 1 + index * (3 + width_);
        if (at + 3 + width_ > file_.size()) return false;
        const std::uint8_t b0 = file_[at], b1 = file_[at + 1], b2 = file_[at + 2];
        if (!(b0 & 0x80)) return Text(b2, name);
        const unsigned prefix = b0 & 0x7f;
        if (prefix >= 4) return false;
        *name = ClassPrefixes[prefix] + std::to_string(b1);
        if (b2 != 0xff) {
            std::string suffix;
            if (!Text(b2, &suffix)) return false;
            *name += ":" + suffix;
        }
        return true;
    }

    //@re D CoreUI StyleData::addStylesToSVGDocument
    // The declaration of a style record: u8 count, then per property the key index, a value count and the value indexes.
    bool ClassDeclaration(std::size_t index, std::vector<std::pair<std::string, std::string>>* properties) const {
        const std::size_t count = file_[styleData_];
        if (index >= count) return false;
        const std::size_t record = styleData_ + 1 + index * (3 + width_);
        if (record + 3 + width_ > file_.size()) return false;
        std::size_t at = styleData_ + Offset(record + 3);
        if (at >= file_.size()) return false;
        const std::size_t propertyCount = file_[at++];
        for (std::size_t i = 0; i < propertyCount; ++i) {
            if (at + 2 > file_.size()) return false;
            std::string key, value;
            if (!Text(file_[at], &key)) return false;
            const std::size_t valueCount = file_[at + 1];
            at += 2;
            if (at + valueCount > file_.size()) return false;
            for (std::size_t k = 0; k < valueCount; ++k) {
                std::string part;
                if (!Text(file_[at + k], &part)) return false;
                value += (k == 0 ? "" : " ") + part;
            }
            at += valueCount;
            properties->emplace_back(key, value);
        }
        return true;
    }

    //@own: the string the id table of the node area gives the node at this offset
    bool IdOf(std::size_t nodeOffset, std::string* id) const {
        const std::size_t count = file_[nodeArea_];
        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t at = nodeArea_ + 1 + i * (1 + width_);
            if (at + 1 + width_ <= file_.size() && Offset(at + 1) == nodeOffset) return Text(file_[at], id);
        }
        return false;
    }

    //@own: one node of the tree, as laid out by NodeRecord::svgNode
    struct Node {
        std::string name;
        std::vector<std::pair<std::size_t, std::size_t>> attributes;  // key index, value index
        std::vector<std::size_t> classes;
        std::vector<std::size_t> children;  // offsets from the node area
    };

    //@re D CoreUI NodeRecord::svgNode
    bool ReadNode(std::size_t offset, Node* node, std::string* error) const {
        const std::size_t at = nodeArea_ + offset;
        if (at + 5 > file_.size()) return Reject(error, at, "node beyond the file");
        if (!Text(file_[at], &node->name)) return Reject(error, at, "node name index has no string");
        const std::size_t attributeCount = file_[at + 2], classCount = file_[at + 3], childCount = file_[at + 4];
        std::size_t cursor = at + 5;
        if (cursor + attributeCount * 2 + classCount + childCount * width_ > file_.size()) {
            return Reject(error, at, "node lists beyond the file");
        }
        for (std::size_t i = 0; i < attributeCount; ++i, cursor += 2) node->attributes.emplace_back(file_[cursor], file_[cursor + 1]);
        for (std::size_t i = 0; i < classCount; ++i, ++cursor) node->classes.push_back(file_[cursor]);
        for (std::size_t i = 0; i < childCount; ++i, cursor += width_) node->children.push_back(Offset(cursor));
        return true;
    }

    //@own: the offset of the root node: after the id pairs at the start of the node area
    std::size_t RootOffset() const { return 1 + std::size_t{file_[nodeArea_]} * (1 + width_); }

    //@own: reports where the file stops being what the decoder reads
    bool Reject(std::string* error, std::size_t offset, const std::string& reason) const {
        if (error != nullptr) *error = "BVG byte " + std::to_string(offset) + ": " + reason;
        return false;
    }

private:
    //@own: an offset of the file's width, little-endian
    std::size_t Offset(std::size_t at) const {
        if (at + width_ > file_.size()) return 0;
        return width_ == 1 ? file_[at] : static_cast<std::size_t>(file_[at] | (file_[at + 1] << 8));
    }

    std::span<const std::uint8_t> file_;
    std::size_t width_ = 2;   // of an offset, in bytes
    std::size_t nodeArea_ = 0;
    std::size_t styleData_ = 0;
    std::vector<std::size_t> stringOffsets_;
};

//@own: the number list inside "matrix(...)"
bool ParseMatrix(const std::string& text, double matrix[6]) {
    if (text.rfind("matrix(", 0) != 0 || text.back() != ')') return false;
    const char* cursor = text.c_str() + 7;
    for (int i = 0; i < 6; ++i) {
        char* end = nullptr;
        matrix[i] = std::strtod(cursor, &end);
        if (end == cursor) return false;
        cursor = end;
        while (*cursor == ' ' || *cursor == ',') ++cursor;
    }
    return *cursor == ')';
}

//@own: maps the absolute commands of a group's units to canvas units; the matrix must not rotate or shear
void MapToCanvas(const double m[6], std::vector<PathCommand>* commands) {
    for (PathCommand& command : *commands) {
        for (std::size_t i = 0; i < command.values.size(); ++i) {
            const bool isX = command.letter == 'H' || (command.letter != 'V' && i % 2 == 0);
            command.values[i] = isX ? command.values[i] * m[0] + m[4] : command.values[i] * m[3] + m[5];
        }
    }
}

} // namespace

//@own: reads one master's file into viewBox, groups and canvas-unit paths
bool DecodeMaster(std::span<const std::uint8_t> file, OutlineMaster* master, std::string* error) {
    Document document(file);
    if (!document.Open(error)) return false;
    Document::Node root;
    if (!document.ReadNode(document.RootOffset(), &root, error)) return false;
    if (root.name != "svg") return document.Reject(error, 0, "the root node is not svg");

    bool haveViewBox = false;
    for (const auto& [key, value] : root.attributes) {
        std::string name;
        if (!document.Text(key, &name) || name != "viewBox") continue;
        const std::uint8_t* data{};
        std::size_t length{};
        if (value < 89 || !document.DocumentString(value - 89, &data, &length)) {
            return document.Reject(error, 0, "the viewBox value is not a document string");
        }
        std::vector<double> numbers;
        if (!DecodeNumericList(data, length, &numbers, error)) return false;
        if (numbers.size() != 4) return document.Reject(error, 0, "the viewBox does not have four numbers");
        for (int i = 0; i < 4; ++i) master->viewBox[i] = numbers[i];
        haveViewBox = true;
    }
    if (!haveViewBox) return document.Reject(error, 0, "the root has no viewBox");

    master->groups.clear();
    for (const std::size_t groupOffset : root.children) {
        Document::Node groupNode;
        if (!document.ReadNode(groupOffset, &groupNode, error)) return false;
        // A circle at the root is the glyph's rotation anchor (id "ra", cx and cy alone; CoreUI's _getAnchor reads it), never a
        // layer: _layerNamesForRenderingMode takes only nodes with a class, and the outline's paths come from the groups.
        if (groupNode.name == "circle") continue;
        if (groupNode.name != "g") return document.Reject(error, groupOffset, "a child of the root is not a g: " + groupNode.name);
        OutlineGroup group;
        document.IdOf(groupOffset, &group.id);  // a group without an id keeps it empty
        for (const auto& [key, value] : groupNode.attributes) {
            std::string name, text;
            if (!document.Text(key, &name) || !document.Text(value, &text)) {
                return document.Reject(error, groupOffset, "a group attribute has no string");
            }
            if (name == "id") group.id = text;
            else if (name == "transform") {
                if (!ParseMatrix(text, group.matrix)) return document.Reject(error, groupOffset, "transform is not a matrix: " + text);
            }
        }
        // SVG: a g without a transform attribute is under the identity (the matrix keeps its default).
        if (group.matrix[1] != 0 || group.matrix[2] != 0) {
            return document.Reject(error, groupOffset, "the group matrix rotates or shears; not read");
        }
        for (const std::size_t pathOffset : groupNode.children) {
            Document::Node pathNode;
            if (!document.ReadNode(pathOffset, &pathNode, error)) return false;
            if (pathNode.name != "path") return document.Reject(error, pathOffset, "a child of g is not a path: " + pathNode.name);
            OutlinePath path;
            for (const std::size_t classIndex : pathNode.classes) {
                std::string className;
                if (!document.ClassName(classIndex, &className)) {
                    return document.Reject(error, pathOffset, "class index " + std::to_string(classIndex) + " has no name");
                }
                path.classes.push_back(className);
            }
            for (const std::size_t classIndex : pathNode.classes) {
                std::vector<std::pair<std::string, std::string>> declared;
                if (!document.ClassDeclaration(classIndex, &declared)) {
                    return document.Reject(error, pathOffset, "class index " + std::to_string(classIndex) + " has no declaration");
                }
                for (auto& property : declared) {
                    if (std::find(path.styles.begin(), path.styles.end(), property) == path.styles.end()) {
                        path.styles.push_back(std::move(property));
                    }
                }
            }
            bool havePath = false;
            for (const auto& [key, value] : pathNode.attributes) {
                std::string name;
                if (!document.Text(key, &name)) continue;
                const bool strokes = name == "data-clipstroke-keyframes";
                if (name != "d" && !strokes) continue;
                const std::uint8_t* data{};
                std::size_t length{};
                if (value < 89 || !document.DocumentString(value - 89, &data, &length)) {
                    return document.Reject(error, pathOffset, "the " + name + " value is not a document string");
                }
                if (strokes) {
                    if (!DecodeNumericList(data, length, &path.strokeKeyframes, error)) return false;
                    continue;
                }
                if (!DecodePath(data, length, &path.commands, error)) return false;
                havePath = true;
            }
            if (!havePath) return document.Reject(error, pathOffset, "a path has no d");
            MapToCanvas(group.matrix, &path.commands);
            group.paths.push_back(std::move(path));
        }
        master->groups.push_back(std::move(group));
    }
    return true;
}

} // namespace Glassier::Symbol::Bvg
