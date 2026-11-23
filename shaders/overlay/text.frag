#version 450

/*
 * Text overlay (TextMaker): fill, outline and drop shadow of the glyphs, from a signed distance field.
 *
 * The atlas stores, for each texel, the distance to the glyph's outline mapped to 0..1: 0.5 on the outline,
 * larger inside, smaller outside, changing by pc.sdf.x per texel. So any outline of the glyph, also a
 * thicker or thinner one, is a level of the field:
 *   fill     d > 0.5
 *   outline  0.5 - width * pc.sdf.x < d < 0.5     (a ring of `width` texels around the fill)
 *   shadow   the filled + outlined shape, read at an offset and with softer edges
 * Edges are antialiased over about one screen pixel: fwidth(d) is how much d changes from one pixel to
 * the next, so the transition stays one pixel wide at any text size.
 * The layers are composited back to front (shadow, outline, fill), with the colors of the text block.
 */

layout(location = 0) in vec2 fragUV;

layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0) uniform sampler2D atlas;

layout(push_constant) uniform PushConstants {
	vec4 fill;
	vec4 outline;
	vec4 shadow;
	vec4 sdf;       // x: distance-field value per atlas texel, y: outline width (texels), zw: shadow offset (UV)
} pc;

// Coverage of the region where the field is above `level`, antialiased over one screen pixel
float coverage(float d, float level, float halfWidth) {
	return smoothstep(level - halfWidth, level + halfWidth, d);
}

// Straight-alpha "over": src drawn on top of dst
vec4 over(vec4 src, vec4 dst) {
	float a = src.a + dst.a * (1.0 - src.a);
	vec3 c = (src.rgb * src.a + dst.rgb * dst.a * (1.0 - src.a)) / max(a, 1e-5);
	return vec4(c, a);
}

void main() {
	float d = texture(atlas, fragUV).r;
	float aa = max(fwidth(d) * 0.7, 1e-4);
	float outlineLevel = 0.5 - pc.sdf.y * pc.sdf.x;

	float fill = coverage(d, 0.5, aa);
	float shape = coverage(d, outlineLevel, aa);    // fill + outline
	// The shadow: the same shape, moved down-right (so read up-left), blurred over about 1.5 texels
	float ds = texture(atlas, fragUV - pc.sdf.zw).r;
	float shadow = coverage(ds, outlineLevel, max(aa, 1.5 * pc.sdf.x));

	vec4 color = vec4(pc.shadow.rgb, pc.shadow.a * shadow);
	color = over(vec4(pc.outline.rgb, pc.outline.a * shape), color);
	color = over(vec4(pc.fill.rgb, pc.fill.a * fill), color);
	outColor = color;
}
