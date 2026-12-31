#pragma once

#include <Glassier/Types.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>

// A printer, or a file in its place, that takes a document a picture for each page. On Windows its pages go to the printer's driver; on Linux they are
// a PDF, which the desktop's portal prints.
namespace Glassier::Platform {

class Printer {
public:
    // The system's dialog, on the thread of the call, which waits for it: the printer, the paper and how many copies. Null when it was cancelled, or
    // could not open (then *error says why).
    static std::unique_ptr<Printer> Choose(const std::string& title, bool landscape, std::string* error);
    // A PDF at a path with no dialog, A4 without margins.
    static std::unique_ptr<Printer> ToFile(const std::filesystem::path& pdf, bool landscape, std::string* error);
    virtual ~Printer() = default;

    // The part of the paper that is printed on, in points, and how many pixels a point of a page's picture has.
    virtual Size Page() const = 0;
    virtual double Scale() const = 0;
    // The document begun, its pages in their order, and its end, which is when it is printed; a printer destroyed before that prints nothing.
    // The picture's channels are sRGB's bytes as fractions, over white.
    virtual bool Begin(const std::string& title, std::string* error) = 0;
    virtual bool Add(const Image& page, std::string* error) = 0;
    virtual bool End(std::string* error) = 0;
};

} // namespace Glassier::Platform
