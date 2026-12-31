#include "Material/ShadowFit.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace Glassier::Material {

//@re D QuartzCore CA::OGL::emit_shadow_round_rect
const std::array<std::array<std::array<float, 11>, 5>, 2> kShadowTerms = {{{{
      {0.0164943412f, 0.0221415665f, -0.0177555159f, 0.00711161224f, -0.00162924803f, 0.000234489184f, -2.18854493e-05f, 1.31987474e-06f, -4.95535026e-08f, 1.05204645e-09f, -9.64248559e-12f},
      {0.103112042f, 0.0217084568f, -0.014264374f, 0.00639661076f, -0.00175491348f, 0.000288580166f, -2.96234102e-05f, 1.92302741e-06f, -7.68093074e-08f, 1.72300174e-09f, -1.66091238e-11f},
      {0.109031491f, 0.0724293217f, -0.0480391048f, 0.0150056873f, -0.00295787887f, 0.000387203356f, -3.376733e-05f, 1.92894981e-06f, -6.91364619e-08f, 1.4085334e-09f, -1.24366489e-11f},
      {0.124484353f, 0.0686041266f, -0.046090126f, 0.0143260853f, -0.00277038151f, 0.00035465532f, -3.04582536e-05f, 1.73174794e-06f, -6.24060661e-08f, 1.28874933e-09f, -1.16026884e-11f},
      {0.0137781473f, 0.0730058029f, 0.00420927536f, -0.0109094679f, 0.00331938243f, -0.000515772321f, 4.80293711e-05f, -2.78487596e-06f, 9.86679396e-08f, -1.95793581e-09f, 1.66902082e-11f},
  }},
 {{
      {0.0163885802f, 0.0180052202f, -0.0133634377f, 0.00573848281f, -0.00146306725f, 0.00023093757f, -2.31952945e-05f, 1.48453455e-06f, -5.85985411e-08f, 1.29969957e-09f, -1.23881209e-11f},
      {0.104948342f, 0.0313302763f, -0.0282563623f, 0.0116329892f, -0.00274081086f, 0.000402273814f, -3.79768207e-05f, 2.30591786e-06f, -8.7003329e-08f, 1.85582105e-09f, -1.70974294e-11f},
      {0.111393496f, 0.09920834f, -0.0671689957f, 0.0249930695f, -0.00570083037f, 0.000830473611f, -7.86230012e-05f, 4.81018787e-06f, -1.83271382e-07f, 3.95104216e-09f, -3.67940539e-11f},
      {0.127175644f, 0.0936819091f, -0.0605879091f, 0.0207361672f, -0.00440210337f, 0.000607525348f, -5.52640304e-05f, 3.2814944e-06f, -1.22200461e-07f, 2.58775534e-09f, -2.37570345e-11f},
      {0.0163567029f, 0.102813281f, -0.0240274593f, 0.000581409957f, 0.000942885352f, -0.000232663486f, 2.78497173e-05f, -1.94506197e-06f, 8.05791487e-08f, -1.83862914e-09f, 1.78286517e-11f},
  }}}};

//@re D QuartzCore CA::OGL::emit_shadow_round_rect
const std::array<std::array<std::array<float, 3>, 5>, 2> kShadowTails = {{{{
      {0.00837679859f, 0.0588943511f, 34.1278381f},
      {0.000145013604f, 0.101803601f, 11.0778904f},
      {0.00923171639f, 0.0680263415f, 27.1986103f},
      {0.00635736296f, 0.0733640417f, 21.0048409f},
      {0.0559945516f, 0.173188895f, 11.1154003f},
  }},
 {{
      {0.0180291608f, 0.00868001021f, 24.7363091f},
      {0.117256001f, -0.00209599989f, 20.0f},
      {0.120034099f, 0.0325940214f, 26.5483494f},
      {0.127117306f, 0.0272325296f, 19.8475208f},
      {0.0126045197f, 0.176797494f, 71.9036789f},
  }}}};

// The polynomial by Horner's rule with fused steps up to a ratio of 20, the exponential past it (0x18e018a18..0x18e018bdc).
//@re D QuartzCore CA::OGL::emit_shadow_round_rect
std::array<float, 5> ShadowFit(float ratio, bool continuous) {
    std::array<float, 5> fit{};
    for (std::size_t k = 0; k < fit.size(); ++k) {
        if (ratio <= 20.0f) {
            const std::array<float, 11>& c = kShadowTerms[continuous ? 1 : 0][k];
            float value = c[10];
            for (std::size_t j = 10; j-- > 0;) value = std::fma(value, ratio, c[j]);
            fit[k] = value;
        } else {
            const std::array<float, 3>& t = kShadowTails[continuous ? 1 : 0][k];
            fit[k] = std::fma(std::exp2(-ratio / t[2]), t[1], t[0]);
        }
    }
    return fit;
}

// 0x18e018be0..0x18e018cac.
//@re D QuartzCore CA::OGL::emit_shadow_round_rect
std::array<float, 7> ShadowUniform(double radius, double sigma, double reach, bool continuous) {
    const std::array<float, 5> f = ShadowFit(static_cast<float>(radius / sigma), continuous);
    const auto scale = static_cast<float>(reach / std::max(sigma * std::numbers::sqrt2, 0.5));
    return {15.0f * (f[0] + f[2]) - 5.0f * f[3] - 20.0f * f[1],
            6.0f * f[3] - 30.0f * f[2] + 60.0f * (f[1] - f[0]),
            15.0f * f[2] + 90.0f * f[0] - 60.0f * f[1],
            20.0f * f[1] - 60.0f * f[0],
            15.0f * f[0],
            scale,
            f[4] * scale};
}

} // namespace Glassier::Material
