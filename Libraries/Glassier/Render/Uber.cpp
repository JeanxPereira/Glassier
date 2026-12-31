#include "Uber.h"

#include <stdexcept>
#include <string>

namespace Glassier::Render {

//@re D QuartzCore fixed_frag_lph_cph
std::uint8_t UberFixedImageCount(std::uint8_t textureFunction, std::uint8_t image0, std::uint8_t image1) {
    // tex_image_count (0x18e1105d0): 0 takes none; 1, 3, 11 (0x18e1105db), the colour matrices 18 to 22 (0x18e1105e2..0x18e1105e6) and 53 one;
    // 5, 6, 7, 10 and 15 two.
    std::uint8_t count = 0;
    switch (textureFunction) {
    case 0: return 0;
    case 1:
    case 3:
    case 11:
    case 18:
    case 19:
    case 20:
    case 21:
    case 22:
    case 53: count = 1; break;
    case 5:
    case 6:
    case 7:
    case 10:
    case 15: count = 2; break;
    default: throw std::logic_error("R1: texture function " + std::to_string(textureFunction) + " of the uber function is not ported");
    }
    // Image function 14 is rr_gaussian_image, a rounded rectangle under a Gaussian (LayerShadow26B131.md, Path 2).
    // Image function 25 is .wwww, the A8 formats (LayerShadow26B131.md).
    // Image function 42 is the destination as the image (UberFragment26B131.md section 6.2: the switch's label 759 returns D).
    const auto read = [](std::uint8_t f) { return f <= 1 || (f >= 9 && f <= 14) || f == 25 || f == 42; };
    if (!read(image0) || (count == 2 && !read(image1)))
        throw std::logic_error("R1: image function " + std::to_string(read(image0) ? image1 : image0) + " is not ported");
    return count;
}

//@re D QuartzCore fixed_frag_lph_cph
bool UberFixedSamples(std::uint8_t f) { return f <= 1 || f == 25; }

//@re D QuartzCore fixed_frag_lph_cph
void UberFixedCheckBlend(std::uint8_t fragmentBlend) {
    if (fragmentBlend <= 36 || (fragmentBlend >= 54 && fragmentBlend <= 57) || fragmentBlend == 42 || fragmentBlend == 43 || fragmentBlend == 53 || fragmentBlend == 63) return;
    throw std::logic_error("R1: fragment blend " + std::to_string(fragmentBlend) + " is not ported");
}

//@re D QuartzCore fixed_frag_lph_cph
bool UberFixedReadsDestination(std::uint8_t textureFunction, std::uint8_t fragmentBlend, std::uint8_t image0, std::uint8_t image1) {
    // Texture function 15 is mix(I1, D, I0.a), 53 the colour matrix over D, image function 42 is D; every fragment blend but 1 and 63 reads D.
    return textureFunction == 15 || textureFunction == 53 || image0 == 42 || image1 == 42 || (fragmentBlend != 63 && fragmentBlend != 1);
}

} // namespace Glassier::Render
