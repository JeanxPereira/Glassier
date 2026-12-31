#include "Material/Recipe/Defaults.h"

namespace Glassier::Material::Recipe {

// The path of constants (0x195f39a64..0x195f39ae4, then the stores at 0x195f3a0b0): every register
// the struct is assembled from is set here, and W22 keeps the 1 it was given at 0x195f399a4.
//@re D DesignLibrary sub_195F39974
DefaultsSettings CustomerDefaultsSettings() {
    DefaultsSettings settings{};
    settings.Word0 = 0;        // W10
    settings.Byte4 = 1;        // W11
    settings.Byte5 = 0;        // W12
    settings.Byte6 = 0;        // W13
    settings.Byte7 = 0;        // W14
    settings.Byte8 = 0;        // W15
    settings.Byte9 = 2;        // W0
    settings.Byte10 = 0;       // W16
    settings.Byte11 = 0;       // W17
    settings.Byte12 = 1;       // W9
    settings.Byte13 = 1;       // W22
    settings.Byte14 = 0;       // W1
    settings.EmptySet = nullptr;   // X5, __swiftEmptySetSingleton
    settings.Word24 = 0;           // X2
    settings.EmptyArray = nullptr; // X4, __swiftEmptyArrayStorage
    settings.Byte40 = 0;       // [var_1A4] & 1, stored 0
    settings.Byte41 = 0;       // WZR
    settings.Byte42 = 0;       // W6
    settings.Byte43 = 1;       // W22
    settings.Word48 = 0;       // X7
    settings.Byte56 = 1;       // W19
    settings.Word64 = 0;       // X26
    settings.Byte72 = 1;       // W27
    settings.Byte73 = 2;       // W24
    settings.Byte74 = 2;       // W25
    settings.Byte75 = 0;       // W30
    settings.Byte76 = 0;       // W23
    settings.Word80 = 0;       // W20
    settings.Byte84 = 1;       // W28
    settings.Byte85 = 0;       // W3
    settings.Word88 = 0;       // var_1C0, zeroed
    settings.Word96 = 0;       // var_1B8, zeroed
    settings.Byte100 = 1;      // W8
    settings.Byte101 = 0;      // var_1C4, zeroed
    return settings;
}

//@own: the Defaults singleton's settings on a customer install, built once; its observer is null, so the recipe reads them plainly
const DefaultsSettings& SharedDefaultsSettings() {
    static const DefaultsSettings settings = CustomerDefaultsSettings();
    return settings;
}

} // namespace Glassier::Material::Recipe
