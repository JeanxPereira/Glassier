#include <Glassier/Symbol/Outline.h>

namespace Glassier::Symbol {

//@own: lookup of a master by its glyph weight
const OutlineMaster* SymbolOutline::Master(int glyphWeight) const {
    for (const OutlineMaster& master : masters) {
        if (master.glyphWeight == glyphWeight) return &master;
    }
    return nullptr;
}

} // namespace Glassier::Symbol
