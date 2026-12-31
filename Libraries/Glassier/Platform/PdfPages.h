#pragma once

#include <Glassier/Platform/Printer.h>
#include <Glassier/Types.h>

#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// A PDF (ISO 32000-1) whose pages are a picture each: a file, or what a Linux desktop's portal is given to print.
namespace Glassier::Platform {

class PdfPages {
public:
    // A page of `paper` points with a picture over the whole of `frame`, which is from the paper's top-left corner.
    void Add(const Image& picture, Size paper, const Rect& frame);
    // The whole file.
    std::string File(const std::string& title) const;

private:
    struct Page {
        Size paper;
        Rect frame;
        int width = 0, height = 0;
        std::string pixels;   // RGB, as RunLengths
    };
    std::vector<Page> pages_;
};

// The pixels as bytes over white: red, green and blue, or with the blue first those of a Windows bitmap, blue, green, red and one unused.
std::string PrintBytes(const Image& picture, bool blueFirst);
// Bytes for a PDF's RunLengthDecode.
std::string RunLengths(const std::string& bytes);

// A sheet of paper, in millimetres; A4 until told. The margins are those of the page as it is read, the paper's size of it upright.
struct PageSetup {
    double width = 210.0, height = 297.0, top = 0.0, left = 0.0, bottom = 0.0, right = 0.0;
    bool landscape = false;
};

// A printer whose pages are a PDF, given whole to `print` at the end.
class PdfPrinter final : public Printer {
public:
    using Print = std::function<bool(const std::string& title, const std::string& pdf, std::string* error)>;
    PdfPrinter(const PageSetup& setup, Print print);
    Size Page() const override;
    double Scale() const override;
    bool Begin(const std::string& title, std::string* error) override;
    bool Add(const Image& page, std::string* error) override;
    bool End(std::string* error) override;

private:
    PageSetup setup_;
    Print print_;
    std::string title_;
    PdfPages pages_;
};
// One that writes a file.
std::unique_ptr<Printer> PdfFile(const std::filesystem::path& pdf, bool landscape);

} // namespace Glassier::Platform
