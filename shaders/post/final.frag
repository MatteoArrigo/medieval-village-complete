#version 450

/*
 * Final pass (render/PostProcess): converts the scene's HDR radiance into display values. The scene is already
 * EXPOSED: the scene shaders multiply their physical result by the camera's exposure (EV100) when they write it
 * (pre-exposure: toTarget in common.glsl), so that the half-float target holds values around 1.
 *   1. bloom: the glow of the bright areas, mixed in before the tone mapping: mix(image, bloom, intensity), with
 *      the bloom image (the sum of the bloom chain's levels, render/PostProcess) normalized to an average
 *   2. tone mapping: a curve T(x) compresses the exposed values into [0, 1], applied per channel, on the
 *      luminance or a mix of the two (toneMap())
 *   3. dithering: noise of about one step of the 8-bit output, against banding (dither())
 * The output is LINEAR: the swap chain is _SRGB, so the hardware applies the sRGB encoding when storing.
 *
 * Display views (pc.view), to inspect the HDR image itself:
 *   0  normal: tone mapping
 *   1  pass-through: the lighting debug views (FrameUBO.lightingView) write plain black and white that must stay
 *      black and white, so the image is only clamped (never tone mapped)
 *   2  invalid pixels: NaN, infinite or negative values in magenta, over the image in dim grey. The float
 *      target stores them instead of clamping them away, and bloom would spread them
 *   3  false color: luminance of the (exposed) image in stops (EV) relative to mid-grey 0.18, one color band
 *      per stop (see falseColor() and the legend in the debug panel)
 *   4  bloom only: the glow image that is mixed in, at full strength (tone mapped)
 * Theory: docs/improvements/01.hdr (03-exposure, 04-tone-mapping).
 */

layout(set = 0, binding = 0) uniform sampler2D hdrImage;   // resolved scene color, same size as the screen
layout(set = 0, binding = 1) uniform sampler2D bloomImage; // the bloom (half size, bilinear): the chain's level 0

// Same order and types as PostProcess::FinalPushConstants
layout(push_constant) uniform PushConstants {
    int view;
    int op;             // OP_ below (PostProcess::ToneMapper)
    int mode;           // MODE_ below (PostProcess::ToneMapMode)
    int maxRgbNorm;     // luminance and mix modes: 1 = scale by the largest channel instead of Y
    float mixFactor;    // mix mode: 0 = luminance, 1 = per channel
    float whitePoint;   // Reinhard extended: the exposed value that maps to 1
    int agxPunchy;      // AgX: 1 = the Punchy look
    int dither;         // 1 = dithering
    uint frame;         // frame number: seed of the dithering noise
    float bloomIntensity;       // the share of the light in the glow (0: no bloom)
    float bloomNormalization;   // 1 / the number of levels summed in the bloom image
} pc;

layout(location = 0) in vec2 fragUV;
layout(location = 0) out vec4 outColor;

const int VIEW_PASS_THROUGH = 1, VIEW_INVALID = 2, VIEW_FALSE_COLOR = 3, VIEW_BLOOM = 4;
const int OP_CLAMP = 0, OP_REINHARD = 1, OP_REINHARD_EXTENDED = 2, OP_HABLE = 3,
          OP_ACES_NARKOWICZ = 4, OP_ACES_HILL = 5, OP_AGX = 6,
          OP_PBR_NEUTRAL = 7;
const int MODE_PER_CHANNEL = 0, MODE_LUMINANCE = 1, MODE_MIX = 2;

const vec3 LUMA = vec3(0.2126, 0.7152, 0.0722);     // Rec. 709 luminance weights
const float MID_GREY = 0.18;

// ---------------------------------------------------------------------------------------------------
// Tone mapping
// ---------------------------------------------------------------------------------------------------

/* Hable's filmic curve (GDC 2010, "Uncharted 2: HDR Lighting"), a rational function with a toe and a shoulder:
 * A shoulder strength, B linear strength, C linear angle, D toe strength, E/F toe numerator/denominator */
float hableF(float x) {
    const float A = 0.15, B = 0.50, C = 0.10, D = 0.20, E = 0.02, F = 0.30;
    return (x * (A * x + C * B) + D * E) / (x * (A * x + B) + D * F) - E / F;
}
float hable(float x) {
    const float W = 11.2;           // linear white point: f(W) is scaled to 1
    const float BIAS = 2.0;         // exposure bias of the original (the curve is designed around it)
    return hableF(BIAS * x) / hableF(W);
}

/* K. Narkowicz, "ACES Filmic Tone Mapping Curve" (2016): a rational curve fitted to the luminance response of
 * the ACES reference rendering (RRT + sRGB ODT). The 0.6 pre-scale matches the exposure of the reference.
 * Applied per channel it ignores ACES' wide-gamut working space, so it over-saturates and skews hues */
float acesNarkowicz(float x) {
    x *= 0.6;
    return clamp(x * (2.51 * x + 0.03) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

/* S. Hill's fit of ACES (2016, MJP's "BakingLab"): the colour goes into ACES' working space (AP1, with the
 * saturation change of the RRT), a per-channel fit of RRT + ODT is applied there, and the result comes back to
 * sRGB primaries. Closer to the reference than Narkowicz's fit, with fewer hue skews.
 * The matrices are written as in the HLSL original (rows): GLSL fills mat3 by columns, so these are the
 * transposes, applied as c * M (row vector) to get the original M * c */
const mat3 ACES_INPUT = mat3(
    0.59719, 0.35458, 0.04823,
    0.07600, 0.90834, 0.01566,
    0.02840, 0.13383, 0.83777);
const mat3 ACES_OUTPUT = mat3(
     1.60475, -0.53108, -0.07367,
    -0.10208,  1.10813, -0.00605,
    -0.00327, -0.07276,  1.07602);
float acesHillCurve(float v) {
    return (v * (v + 0.0245786) - 0.000090537) / (v * (0.983729 * v + 0.4329510) + 0.238081);
}
vec3 acesHill(vec3 c) {
    c = c * ACES_INPUT;
    c = vec3(acesHillCurve(c.r), acesHillCurve(c.g), acesHillCurve(c.b));
    return clamp(c * ACES_OUTPUT, 0.0, 1.0);
}

/* AgX (T. Sobotka; Blender's default view since 4.0), real-time version after B. Wrensch (2023):
 *   1. inset matrix: pulls the primaries slightly towards grey, so that saturated colors compress towards
 *      white along a stable hue instead of skewing
 *   2. log2 encoding over [-12.47, +4.03] EV (mid-grey 0.18 lands at ~0.61), then a sigmoid (polynomial fit)
 *   3. outset matrix (inverse of the inset), and an optional look (ASC CDL: slope, offset, power, saturation)
 * The sigmoid's output is DISPLAY-ENCODED (about a 2.2 power): it is linearized with pow(2.2), because the sRGB
 * swap chain encodes again (without it the image would be encoded twice: washed out).
 * These matrices are already written for GLSL (by columns) */
const mat3 AGX_INSET = mat3(
    0.842479062253094, 0.0423282422610123, 0.0423756549057051,
    0.0784335999999992, 0.878468636469772, 0.0784336,
    0.0792237451477643, 0.0791661274605434, 0.879142973793104);
const mat3 AGX_OUTSET = mat3(
    1.19687900512017, -0.0528968517574562, -0.0529716355144438,
    -0.0980208811401368, 1.15190312990417, -0.0980434501171241,
    -0.0990297440797205, -0.0989611768448433, 1.15107367264116);
const float AGX_MIN_EV = -12.47393, AGX_MAX_EV = 4.026069;

/* Log encoding and sigmoid of one channel: display-encoded output */
float agxSigmoid(float x) {
    float e = (clamp(log2(max(x, 1e-10)), AGX_MIN_EV, AGX_MAX_EV) - AGX_MIN_EV) / (AGX_MAX_EV - AGX_MIN_EV);
    float e2 = e * e, e4 = e2 * e2;     // 6th-order polynomial fit of the default contrast curve
    return 15.5 * e4 * e2 - 40.14 * e4 * e + 31.96 * e4 - 6.868 * e2 * e + 0.4298 * e2 + 0.1191 * e - 0.00232;
}
vec3 agx(vec3 c) {
    c = AGX_INSET * c;
    c = vec3(agxSigmoid(c.r), agxSigmoid(c.g), agxSigmoid(c.b));
    if (pc.agxPunchy != 0) {           // "Punchy" look (slope 1, offset 0, power 1.35, saturation 1.4)
        c = pow(max(c, 0.0), vec3(1.35));
        float luma = dot(c, LUMA);
        c = luma + 1.4 * (c - luma);
    }
    c = AGX_OUTSET * c;
    return pow(clamp(c, 0.0, 1.0), vec3(2.2));  // display-encoded -> linear (clamped first: pow of a negative is NaN)
}

/* Khronos PBR Neutral (2024): a material's base color under neutral lighting comes out unchanged. A small
 * offset removes a toe near black; values are the identity up to 0.76, then a rational shoulder compresses the
 * peak (largest channel) and the color desaturates towards white as the compression grows */
const float NEUTRAL_START = 0.8 - 0.04;     // start of the compression
const float NEUTRAL_DESATURATION = 0.15;
float pbrNeutralShoulder(float peak) {
    const float d = 1.0 - NEUTRAL_START;
    return peak < NEUTRAL_START ? peak : 1.0 - d * d / (peak + d - NEUTRAL_START);
}
float pbrNeutralOffset(float x) {           // x: the smallest channel
    return x < 0.08 ? x - 6.25 * x * x : 0.04;
}
vec3 pbrNeutral(vec3 c) {
    c -= pbrNeutralOffset(min(c.r, min(c.g, c.b)));
    float peak = max(c.r, max(c.g, c.b));
    if (peak < NEUTRAL_START) return c;
    float newPeak = pbrNeutralShoulder(peak);
    c *= newPeak / peak;
    float g = 1.0 - 1.0 / (NEUTRAL_DESATURATION * (peak - newPeak) + 1.0);
    return mix(c, vec3(newPeak), g);
}

/* The operator's curve T(x), for an exposed value x >= 0 (the 1D part of the operators that also have color
 * matrices: the luminance mode uses only this) */
float curve(float x) {
    switch (pc.op) {
        case OP_REINHARD:
            return x / (1.0 + x);                   // white only at infinity: mid-grey 0.18 -> 0.15
        case OP_REINHARD_EXTENDED: {
            float w2 = pc.whitePoint * pc.whitePoint;
            return x * (1.0 + x / w2) / (1.0 + x);  // exactly 1 at the white point, above 1 beyond it
        }
        case OP_HABLE:
            return hable(x);                        // mid-grey 0.18 -> 0.13, white at 11.2 / 2 = 5.6
        case OP_ACES_NARKOWICZ:
            return acesNarkowicz(x);                // mid-grey 0.18 -> 0.14, white (0.99) at ~10
        case OP_ACES_HILL:
            return clamp(acesHillCurve(x), 0.0, 1.0);   // mid-grey 0.18 -> 0.11, white (0.99) at ~16
        case OP_AGX:
            return pow(clamp(agxSigmoid(x), 0.0, 1.0), 2.2);  // mid-grey 0.18 -> 0.21, white at 2^4.03 = 16.3
        case OP_PBR_NEUTRAL:
            // Only the shoulder: the toe offset is defined on the smallest channel of a color, and applied to
            // the luminance it would darken every dark saturated color. Mid-grey stays 0.18, 1 only at infinity
            return pbrNeutralShoulder(x);
        default:
            return min(x, 1.0);                     // clamp
    }
}

/* The operator's own form: T on R, G and B separately (in its own color space, for the operators that have
 * one). Bright colors desaturate towards white, but the ratios between the channels, hence the hue, change
 * along the way */
vec3 toneMapPerChannel(vec3 c) {
    switch (pc.op) {
        case OP_ACES_HILL:
            return acesHill(c);
        case OP_AGX:
            return agx(c);
        case OP_PBR_NEUTRAL:
            return pbrNeutral(c);
        default:
            return vec3(curve(c.r), curve(c.g), curve(c.b));
    }
}

/* The color scaled by T(n)/n, with n the luminance Y (or the largest channel): hue and saturation are kept.
 * With Y, the strongest channel of a saturated color can still exceed 1 (clipped by the caller); with the
 * largest channel, nothing exceeds 1, but saturated colors never reach white */
vec3 toneMapLuminance(vec3 c) {
    float n = pc.maxRgbNorm != 0 ? max(c.r, max(c.g, c.b)) : dot(c, LUMA);
    return n > 0.0 ? c * (curve(n) / n) : vec3(0.0);
}

vec3 toneMap(vec3 c) {
    if (pc.mode == MODE_PER_CHANNEL) return toneMapPerChannel(c);
    if (pc.mode == MODE_LUMINANCE) return toneMapLuminance(c);
    return mix(toneMapLuminance(c), toneMapPerChannel(c), pc.mixFactor);
}

// ---------------------------------------------------------------------------------------------------
// Dithering
// ---------------------------------------------------------------------------------------------------

/* The output is quantized to 8 bits per channel by the swap chain. In smooth dark gradients (the night sky) the
 * steps between two levels are visible as bands. Adding noise of about one step before the quantization turns
 * them into a fine grain. The step is one unit of the ENCODED (sRGB) signal, while this shader writes linear
 * values: so the color is encoded here, the noise added, and the result decoded again (the hardware then encodes
 * it when storing, and the noise survives). The noise has a triangular distribution in [-1, +1] steps (the sum
 * of two uniform values): its error does not depend on the signal, unlike uniform noise */

/* PCG hash (Jarzynski and Olano, "Hash Functions for GPU Rendering", 2020) */
uint pcg(uint v) {
    uint state = v * 747796405u + 2891336453u;
    uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}
float uniform01(inout uint seed) {
    seed = pcg(seed);
    return float(seed) * (1.0 / 4294967296.0);
}

vec3 srgbEncode(vec3 c) {
    return mix(12.92 * c, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), c));
}
vec3 srgbDecode(vec3 e) {
    return mix(e / 12.92, pow((e + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), e));
}

/* c: linear display value in [0, 1] */
vec3 dither(vec3 c) {
    // A different noise for every pixel, frame and channel (the frame number makes it change over time, which
    // the eye averages; the captures are still deterministic, their frames being fixed)
    uint seed = pcg(uint(gl_FragCoord.x) + pcg(uint(gl_FragCoord.y) + pcg(pc.frame)));
    vec3 noise;
    for (int i = 0; i < 3; ++i) noise[i] = uniform01(seed) + uniform01(seed) - 1.0;
    vec3 e = srgbEncode(c) + noise / 255.0;
    return srgbDecode(clamp(e, 0.0, 1.0));
}

// ---------------------------------------------------------------------------------------------------
// Debug views
// ---------------------------------------------------------------------------------------------------

/* Stops around mid-grey -> color. The bands match DebugPanel's legend (FALSE_COLOR_BANDS) */
vec3 falseColor(float ev) {
    const vec3 bands[11] = vec3[](
        vec3(0.10, 0.00, 0.20),     // <= -5 EV: almost black
        vec3(0.35, 0.00, 0.60),     //    -4
        vec3(0.00, 0.10, 0.90),     //    -3
        vec3(0.00, 0.50, 1.00),     //    -2
        vec3(0.00, 0.80, 0.80),     //    -1
        vec3(0.10, 0.80, 0.10),     //     0: mid-grey
        vec3(0.70, 0.90, 0.10),     //    +1
        vec3(1.00, 0.90, 0.00),     //    +2
        vec3(1.00, 0.55, 0.00),     //    +3
        vec3(1.00, 0.10, 0.00),     //    +4
        vec3(1.00, 1.00, 1.00)      // >= +5 EV: far above white
    );
    int i = clamp(int(floor(ev + 0.5)) + 5, 0, 10);
    return bands[i];
}

void main() {
    vec3 c = texelFetch(hdrImage, ivec2(gl_FragCoord.xy), 0).rgb;

    if (pc.view == VIEW_PASS_THROUGH) {
        outColor = vec4(clamp(c, 0.0, 1.0), 1.0);
        return;
    }
    if (pc.view == VIEW_INVALID) {
        bool invalid = any(isnan(c)) || any(isinf(c)) || any(lessThan(c, vec3(0.0)));
        outColor = invalid ? vec4(1.0, 0.0, 1.0, 1.0) : vec4(vec3(0.25 * clamp(dot(c, LUMA), 0.0, 1.0)), 1.0);
        return;
    }

    vec3 exposed = max(c, vec3(0.0));     // (negative values are bugs: see the invalid-pixels view)
    // Bloom: a share of every pixel's light is spread around it (energy-preserving: a uniform image is unchanged)
    if (pc.bloomIntensity > 0.0) {
        vec3 glow = textureLod(bloomImage, fragUV, 0.0).rgb * pc.bloomNormalization;
        if (pc.view == VIEW_BLOOM) {
            outColor = vec4(clamp(toneMap(glow), 0.0, 1.0), 1.0);
            return;
        }
        exposed = mix(exposed, glow, pc.bloomIntensity);
    }
    if (pc.view == VIEW_FALSE_COLOR) {
        float y = max(dot(exposed, LUMA), 1e-6);
        outColor = vec4(falseColor(log2(y / MID_GREY)), 1.0);
        return;
    }
    // The luminance mode can leave a channel above 1, Reinhard extended everything above the white point
    vec3 display = clamp(toneMap(exposed), 0.0, 1.0);
    if (pc.dither != 0) display = dither(display);
    outColor = vec4(display, 1.0);
}
