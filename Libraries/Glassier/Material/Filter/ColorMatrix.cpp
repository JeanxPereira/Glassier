#include <Glassier/Material/ColorMatrix.h>

#include <bit>
#include <cmath>
#include <cstdint>

namespace Glassier::Material::Filter {

namespace {

//@own: writes a constant read from the binary as its bit pattern
constexpr float F(std::uint32_t bits) { return std::bit_cast<float>(bits); }

// The RGB to YCbCr matrix (rows Y, Cb, Cr, A) the composite starts from.
constexpr ColorMatrix kRgbToYcc = {{
    F(0x3e59b3d0u), F(0x3f371759u), F(0x3d93dd98u), F(0x00000000u), F(0x00000000u),
    F(0xbdeab368u), F(0xbec55326u), F(0x3f000000u), F(0x00000000u), F(0x3f000000u),
    F(0x3f000000u), F(0xbee88ce7u), F(0xbd3b98c8u), F(0x00000000u), F(0x3f000000u),
    F(0x00000000u), F(0x00000000u), F(0x00000000u), F(0x3f800000u), F(0x00000000u),
}};

// The YCbCr to RGB matrix it ends with.
constexpr ColorMatrix kYccToRgb = {{
    F(0x3f800000u), F(0x00000000u), F(0x3fc9930cu), F(0x00000000u), F(0xbf49930cu),
    F(0x3f800000u), F(0xbe3fd1ddu), F(0xbeefadf3u), F(0x00000000u), F(0x3ea7cb71u),
    F(0x3f800000u), F(0x3fed844du), F(0x00000000u), F(0x00000000u), F(0xbf6d844du),
    F(0x00000000u), F(0x00000000u), F(0x00000000u), F(0x3f800000u), F(0x00000000u),
}};

//@own: a short name for the fused multiply-add the bodies are made of
float fma(float a, float b, float c) { return std::fmaf(a, b, c); }

} // namespace

//@re D QuartzCore CA::concat
void concat(ColorMatrix& out, const ColorMatrix& a, const ColorMatrix& b) {
    const float* a2 = a.m;
    const float* a3 = b.m;
    float* a1 = out.m;

    const float v4 = a2[2];
    const float v3 = a2[3];
    const float v6 = a3[14];
    const float v5 = a3[15];
    const float v7 = a3[10];
    const float v8 = a3[11];
    const float v9 = a2[1];
    const float v11 = a3[4];
    const float v10 = a3[5];
    const float v12 = a3[1];

    a1[0] = fma(a3[0], a2[0], fma(v10, v9, fma(v7, v4, v5 * v3)));
    const float v14 = a2[7];
    const float v13 = a2[8];
    const float v15 = a2[5];
    const float v16 = a2[6];
    const float v18 = a3[16];
    const float v17 = a3[17];
    const float v19 = a3[6];
    const float v20 = a3[7];
    const float v21 = a2[0];
    a1[1] = fma(v12, a2[0], fma(v19, v9, fma(v8, v4, v18 * v3)));
    const float v23 = a3[0];
    const float v22 = a3[1];
    const float v24 = fma(a3[0], v15, fma(v16, v10, fma(v14, v7, v13 * v5)));
    const float v26 = a2[12];
    const float v25 = a2[13];
    const float v27 = fma(v26, v7, v25 * v5);
    const float v29 = a3[12];
    const float v28 = a3[13];
    const float v30 = a2[1];
    const float v31 = a3[3];
    a1[2] = fma(a3[2], v21, fma(v20, v30, fma(v29, v4, v17 * v3)));
    const float v33 = a3[18];
    const float v32 = a3[19];
    const float v34 = a2[2];
    const float v35 = a3[8];
    const float v36 = a3[9];
    a1[3] = fma(v31, v21, fma(v35, v30, fma(v28, v34, v33 * v3)));
    const float v37 = fma(v11, v21, fma(v36, v30, fma(v6, v34, fma(v32, a2[3], a2[4]))));
    const float v38 = a2[10];
    const float v39 = a2[11];
    a1[4] = v37;
    a1[5] = v24;
    const float v40 = a3[4];
    const float v41 = a3[5];
    const float v42 = fma(v38, v23, fma(v41, v39, v27));
    const float v43 = fma(v19, v16, fma(v8, v14, v18 * v13));
    const float v44 = a2[5];
    a1[6] = fma(v22, v44, v43);
    const float v45 = a2[6];
    const float v46 = fma(v45, v20, fma(v29, v14, v17 * v13));
    const float v48 = a3[2];
    const float v47 = a3[3];
    a1[7] = fma(v48, v44, v46);
    const float v49 = a2[7];
    a1[8] = fma(v47, v44, fma(v49, v28, fma(v35, v45, v33 * v13)));
    const float v50 = fma(v40, v44, fma(a2[8], v32, fma(v36, v45, fma(v6, v49, a2[9]))));
    a1[10] = v42;
    const float v52 = a2[17];
    const float v51 = a2[18];
    const float v53 = a3[6];
    const float v54 = a3[7];
    const float v55 = fma(v53, v39, fma(v8, v26, v18 * v25));
    const float v56 = a2[10];
    a1[11] = fma(v56, v22, v55);
    const float v57 = a3[11];
    const float v58 = a2[16];
    const float v59 = fma(a2[15], v23, fma(v58, v41, fma(a3[10], v52, v51 * v5)));
    const float v60 = fma(v29, v26, v17 * v25);
    const float v61 = a2[11];
    a1[12] = fma(v54, v61, fma(v48, v56, v60));
    const float v62 = a2[12];
    const float v63 = fma(v62, v28, fma(v47, v56, v33 * v25));
    a1[9] = v50;
    const float v64 = a3[8];
    const float v65 = a3[9];
    a1[13] = fma(v64, v61, v63);
    const float v66 = a2[13];
    const float v67 = a2[14];
    a1[15] = v59;
    const float v68 = fma(v53, v58, v18 * v51);
    const float v69 = a2[15];
    a1[16] = fma(v69, v22, fma(v57, v52, v68));
    const float v70 = v17 * v51;
    const float v71 = a2[16];
    const float v72 = a3[13];
    a1[17] = fma(v71, v54, fma(a3[12], v52, fma(v48, v69, v70)));
    const float v73 = a2[17];
    a1[18] = fma(v72, v73, fma(v64, v71, fma(v47, v69, v33 * v51)));
    a1[14] = fma(v65, v61, fma(v66, v32, fma(v40, v56, fma(v6, v62, v67))));
    a1[19] = fma(a3[14], v73, fma(a2[18], v32, fma(v65, v71, fma(v40, v69, a2[19]))));
}

//@re D QuartzCore CA::ColorMatrix::set_ycc_composite
void ColorMatrix::set_ycc_composite(float white, float black, float saturation, const float* fill) {
    ColorMatrix gain {};
    gain.m[0] = white - black;
    gain.m[4] = black;
    gain.m[6] = 1.0f;
    gain.m[12] = 1.0f;
    gain.m[18] = 1.0f;

    const float v7 = static_cast<float>(0.5 - static_cast<double>(saturation) * 0.5);
    ColorMatrix sat {};
    sat.m[0] = 1.0f;
    sat.m[6] = saturation;
    sat.m[9] = v7;
    sat.m[12] = saturation;
    sat.m[14] = v7;
    sat.m[18] = 1.0f;

    ColorMatrix t1 {};
    ColorMatrix t2 {};
    concat(t1, gain, kRgbToYcc);
    concat(t2, sat, t1);
    concat(t1, kYccToRgb, t2);

    const float keep = 1.0f - fill[3];
    for (float& e : t1.m) {
        e = e * keep;
    }
    t1.m[4] = t1.m[4] + fill[0];
    t1.m[9] = t1.m[9] + fill[1];
    t1.m[14] = t1.m[14] + fill[2];
    t1.m[18] = t1.m[18] + fill[3];
    *this = t1;
}

} // namespace Glassier::Material::Filter
