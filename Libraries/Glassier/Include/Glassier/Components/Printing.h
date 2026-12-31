#pragma once

#include <Glassier/Components/ControlArt.h>
#include <Glassier/Platform/Printer.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

// Printing views, each a page: NSPrintOperation(view:) with the system's own dialog in the place of AppKit's panel. The pages are drawn as pictures, up to
// 300 pixels to the inch, in the light appearance on white.
//
// Open seams: PrintPanel (AppKit's panel with its preview, NSPrintPanel, is not read), PrintPagination (a view longer than a page is not broken into
// several: the program gives the pages), PrintVectors (a text of a page is not text in a PDF), PrintAside (the pages are drawn on the window's
// thread, which waits for them).
namespace Glassier::Components {

struct PrintDocument {
    std::string title;                                                   // what the printer's queue calls it
    std::function<std::vector<Runtime::Element>(Size page)> pages;       // asked once the paper is known: the size of what is printed on, in points
    bool landscape = false;                                              // offered first; the person may turn it
    std::function<void(bool printed)> ended = {};                        // false when it was given up or failed
};

// The document on a printer, drawn with the art of an assets root (Env<ControlArtKey>). False and *error when a page cannot be drawn or the printer fails.
bool Print(Platform::Printer& printer, const PrintDocument& document, const std::shared_ptr<const ControlArt>& art, std::string* error);

} // namespace Glassier::Components
