#version 450

/*
 * Final pass (render/PostProcess): converts the scene's HDR radiance into display values.
 * The output is LINEAR: the swap chain is _SRGB, so the hardware applies the sRGB encoding when storing.
 * For now each channel is clamped to [0, 1], which reproduces the old pipeline (no exposure, no tone mapping).
 *
 * Display views (pc.view), to inspect the HDR image itself:
 *   0  normal
 *   1  pass-through: the lighting debug views (FrameUBO.debug.x) write plain black and white that must stay
 *      black and white, so the image is only clamped (never exposed or tone mapped)
 *   2  invalid pixels: NaN, infinite or negative values in magenta, over the image in dim grey. The float
 *      target stores them instead of clamping them away, and bloom would spread them
 *   3  false color: luminance in stops (EV) relative to mid-grey 0.18, one color band per stop
 *      (see falseColor() and the legend in the debug panel)
 */

layout(set = 0, binding = 0) uniform sampler2D hdrImage;   // resolved scene color, same size as the screen

layout(push_constant) uniform PushConstants {
    int view;
} pc;

layout(location = 0) in vec2 fragUV;
layout(location = 0) out vec4 outColor;

const vec3 LUMA = vec3(0.2126, 0.7152, 0.0722);     // Rec. 709 luminance weights
const float MID_GREY = 0.18;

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

    if (pc.view == 2) {
        bool invalid = any(isnan(c)) || any(isinf(c)) || any(lessThan(c, vec3(0.0)));
        outColor = invalid ? vec4(1.0, 0.0, 1.0, 1.0) : vec4(vec3(0.25 * clamp(dot(c, LUMA), 0.0, 1.0)), 1.0);
        return;
    }
    if (pc.view == 3) {
        float y = max(dot(c, LUMA), 1e-6);
        outColor = vec4(falseColor(log2(y / MID_GREY)), 1.0);
        return;
    }
    // Views 0 and 1 are the same for now: the normal view will be exposed and tone mapped
    outColor = vec4(clamp(c, 0.0, 1.0), 1.0);
}
