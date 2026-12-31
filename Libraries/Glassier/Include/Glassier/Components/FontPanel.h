#pragma once

#include <Glassier/Components/Font.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Text/Fonts.h>

#include <span>
#include <string>
#include <vector>

// AppKit's font panel (NSFontPanel) as a view, and a button that opens it: the machine's families, the faces of the one chosen and the sizes, with a
// search over the families' names and the font's own name written in it. Another family keeps the face nearest the one there was.
//
//     FontPicker(font)
//     Text("Agora").Font(font)
//
// Notes: AppKit\ImageWellRuler26B131.md.
//
// Open seams: FontPanelMetrics (its places and sizes are not read: they are the lists' and the fields' own here), FontPanelWindow (it is in a popover, not in a
// window of its own that follows what is being edited), FontPanelCollections (of the collections, All Fonts and Fixed Width: not Recently Used, Favorites
// nor those a person makes), FontPanelEffects (its toolbar's underline, colours and shadow), FontPanelSystem (the system's own font is in no list, and choosing
// another leaves it), FontPanelSizes (the list of sizes is not edited).
namespace Glassier::Components {

// The font of a face of the machine's: by its family where the weight and the slant tell it from the family's others, else by its own name.
Font FontOf(std::span<const Text::InstalledFont> fonts, const Text::InstalledFont& face, double pointSize);
// What a font is called: "Georgia Bold", "System" for the system's.
std::string FontName(const Font& font);

Runtime::Element FontPanel(Runtime::Binding<Font> font);
Runtime::Element FontPicker(Runtime::Binding<Font> font);

} // namespace Glassier::Components
