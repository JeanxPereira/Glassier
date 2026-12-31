#include "Platform/PdfPages.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <utility>

namespace Glassier::Platform {

namespace {

constexpr double kPointsInMillimetre = 72.0 / 25.4;

//@own: a number as a PDF writes it
std::string Number(double value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.3f", value);
    // The C locale's point, whatever the process's is.
    std::string out = text;
    std::ranges::replace(out, ',', '.');
    return out;
}

//@own: UTF-8 as a text string of a PDF: UTF-16 with its mark, in hexadecimal
std::string TextString(const std::string& utf8) {
    std::string out = "<FEFF";
    const auto unit = [&](std::uint32_t u) {
        char text[8];
        std::snprintf(text, sizeof(text), "%04X", static_cast<unsigned>(u));
        out += text;
    };
    for (std::size_t i = 0; i < utf8.size();) {
        const auto first = static_cast<unsigned char>(utf8[i]);
        const std::size_t length = first < 0x80 ? 1 : first < 0xE0 ? 2 : first < 0xF0 ? 3 : 4;
        std::uint32_t code = length == 1 ? first : first & (0x7Fu >> length);
        for (std::size_t j = 1; j < length && i + j < utf8.size(); ++j) code = code << 6 | (static_cast<unsigned char>(utf8[i + j]) & 0x3Fu);
        if (code < 0x10000) unit(code);
        else unit(0xD800 + ((code - 0x10000) >> 10)), unit(0xDC00 + ((code - 0x10000) & 0x3FF));
        i += length;
    }
    return out + ">";
}

} // namespace

// A count under 128 is of that many bytes and one more as they are; one above it, of 257 less it of the byte that follows; 128 is the end.
//@own: RunLengthDecode's other way
std::string RunLengths(const std::string& bytes) {
    std::string out;
    std::size_t plain = 0;   // where the bytes that are no run began
    const auto flush = [&](std::size_t end) {
        for (; plain < end; plain += std::min<std::size_t>(128, end - plain)) {
            const std::size_t some = std::min<std::size_t>(128, end - plain);
            out += static_cast<char>(some - 1);
            out.append(bytes, plain, some);
        }
    };
    for (std::size_t i = 0; i < bytes.size();) {
        std::size_t end = i + 1;
        while (end < bytes.size() && end - i < 128 && bytes[end] == bytes[i]) ++end;
        if (end - i >= 3) flush(i), out += static_cast<char>(257 - (end - i)), out += bytes[i], plain = end;
        i = end;
    }
    flush(bytes.size());
    return out + static_cast<char>(128);
}

//@own: see the header
std::string PrintBytes(const Image& picture, bool blueFirst) {
    const std::size_t count = static_cast<std::size_t>(picture.width) * static_cast<std::size_t>(picture.height), per = blueFirst ? 4 : 3;
    std::string out(count * per, '\0');
    for (std::size_t i = 0; i < count; ++i) {
        const float* const c = picture.rgba.data() + i * 4;
        for (std::size_t k = 0; k < 3; ++k) {
            const float over = c[k] + (1.0f - std::clamp(c[3], 0.0f, 1.0f));   // premultiplied
            out[i * per + (blueFirst ? 2 - k : k)] = static_cast<char>(static_cast<unsigned char>(std::lround(std::clamp(over, 0.0f, 1.0f) * 255.0f)));
        }
    }
    return out;
}

//@own: see the header
void PdfPages::Add(const Image& picture, Size paper, const Rect& frame) { pages_.push_back({paper, frame, picture.width, picture.height, RunLengths(PrintBytes(picture, false))}); }

// The catalog, the tree of pages and the title, then for each page itself, what it draws and its picture.
//@own: see the header
std::string PdfPages::File(const std::string& title) const {
    std::string out = "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n";
    std::vector<std::size_t> offsets;
    const auto object = [&](const std::string& body) {
        offsets.push_back(out.size());
        out += std::to_string(offsets.size()) + " 0 obj\n" + body + "\nendobj\n";
    };
    const auto stream = [&](const std::string& entries, const std::string& data) { object("<<" + entries + " /Length " + std::to_string(data.size()) + ">>\nstream\n" + data + "\nendstream"); };
    constexpr std::size_t kFirst = 4;
    std::string kids;
    for (std::size_t i = 0; i < pages_.size(); ++i) kids += std::to_string(kFirst + 3 * i) + " 0 R ";
    object("<</Type /Catalog /Pages 2 0 R>>");
    object("<</Type /Pages /Count " + std::to_string(pages_.size()) + " /Kids [" + kids + "]>>");
    object("<</Title " + TextString(title) + ">>");
    for (std::size_t i = 0; i < pages_.size(); ++i) {
        const Page& page = pages_[i];
        const std::size_t own = kFirst + 3 * i;
        object("<</Type /Page /Parent 2 0 R /MediaBox [0 0 " + Number(page.paper.width) + " " + Number(page.paper.height) + "] /Contents " + std::to_string(own + 1) +
               " 0 R /Resources <</XObject <</P " + std::to_string(own + 2) + " 0 R>>>>>>");
        // From the paper's bottom up.
        stream("", "q " + Number(page.frame.width) + " 0 0 " + Number(page.frame.height) + " " + Number(page.frame.x) + " " + Number(page.paper.height - page.frame.y - page.frame.height) + " cm /P Do Q");
        stream("/Type /XObject /Subtype /Image /Width " + std::to_string(page.width) + " /Height " + std::to_string(page.height) + " /ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /RunLengthDecode", page.pixels);
    }
    const std::size_t table = out.size();
    out += "xref\n0 " + std::to_string(offsets.size() + 1) + "\n0000000000 65535 f \n";
    for (const std::size_t offset : offsets) {
        char line[24];
        std::snprintf(line, sizeof(line), "%010zu 00000 n \n", offset);
        out += line;
    }
    return out + "trailer\n<</Size " + std::to_string(offsets.size() + 1) + " /Root 1 0 R /Info 3 0 R>>\nstartxref\n" + std::to_string(table) + "\n%%EOF\n";
}

//@own: the paper turned, where it is
PdfPrinter::PdfPrinter(const PageSetup& setup, Print print) : setup_(setup), print_(std::move(print)) {
    if (setup_.landscape) std::swap(setup_.width, setup_.height);
}
//@own: the paper within its margins
Size PdfPrinter::Page() const { return {(setup_.width - setup_.left - setup_.right) * kPointsInMillimetre, (setup_.height - setup_.top - setup_.bottom) * kPointsInMillimetre}; }
//@own: 300 to the inch
double PdfPrinter::Scale() const { return 300.0 / 72.0; }
//@own: the title kept
bool PdfPrinter::Begin(const std::string& title, std::string*) { return title_ = title, pages_ = {}, true; }
//@own: a page more
bool PdfPrinter::Add(const Image& page, std::string*) {
    const Size size = Page();
    pages_.Add(page, {setup_.width * kPointsInMillimetre, setup_.height * kPointsInMillimetre}, {setup_.left * kPointsInMillimetre, setup_.top * kPointsInMillimetre, size.width, size.height});
    return true;
}
//@own: the file, whole
bool PdfPrinter::End(std::string* error) { return print_(title_, pages_.File(title_), error); }

//@own: see the header
std::unique_ptr<Printer> PdfFile(const std::filesystem::path& pdf, bool landscape) {
    PageSetup setup;
    setup.landscape = landscape;
    return std::make_unique<PdfPrinter>(setup, [pdf](const std::string&, const std::string& bytes, std::string* error) {
        std::ofstream out(pdf, std::ios::binary);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        out.close();
        if (!out.fail()) return true;
        if (error != nullptr) *error = "the PDF could not be written";
        return false;
    });
}

} // namespace Glassier::Platform
