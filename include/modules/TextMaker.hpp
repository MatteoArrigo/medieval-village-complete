#pragma once
/*
 * TextMaker: text drawn over the scene, inside the final render pass (see Hud for its use).
 *
 * The glyphs come from TrueType fonts (.ttf), rendered once at start-up with stb_truetype into one atlas
 * texture as SIGNED DISTANCE FIELDS: each texel stores the distance to the glyph's outline (0.5 = on the
 * outline, more inside, less outside) instead of a coverage. The fragment shader (shaders/overlay/text.frag)
 * rebuilds from it, at any size and still sharp: the fill, an outline around it and a soft drop shadow.
 *
 * Usage:
 *   init(bp, width, height, renderPass, {font files})   all the fonts the styles will use
 *   print(id, text, style, anchor, offset)              creates or replaces text block `id`
 *   removeText(id)
 *   draw(commandBuffer, frameIndex)                     inside the render pass, after the scene
 *
 * Text is UTF-8; the atlas holds the printable ASCII and Latin-1 characters (accented letters).
 * Characters missing from the font are drawn as '?'. '\n' starts a new line.
 */

#include <map>
#include <unordered_map>
#include "stb_truetype.h"

/* Where a text block is placed: the same point of the screen and of the block's bounding box coincide
 * (TOP_RIGHT: the block's top-right corner at the screen's top-right corner), then the block is moved
 * by an offset in pixels (x to the right, y down). The position in pixels does not depend on the window
 * size, so margins stay the same when the window is resized. */
enum class TextAnchor {TOP_LEFT, TOP, TOP_RIGHT, LEFT, CENTER, RIGHT, BOTTOM_LEFT, BOTTOM, BOTTOM_RIGHT};

/* Alignment of the lines inside a multi-line block */
enum class TextAlign {LEFT, CENTER, RIGHT};

/* How a text block looks */
struct TextStyle {
	std::string font;                           // .ttf file, one of those passed to TextMaker::init
	float size = 28.0f;                         // em size in pixels (about 1.15 x size between lines)
	TextAlign align = TextAlign::LEFT;
	glm::vec4 fill = {1.0f, 1.0f, 1.0f, 1.0f};
	glm::vec4 outline = {0.0f, 0.0f, 0.0f, 1.0f};   // alpha 0: no outline
	glm::vec4 shadow = {0.0f, 0.0f, 0.0f, 0.0f};    // alpha 0: no shadow

	bool operator==(const TextStyle &o) const {
		return font == o.font && size == o.size && align == o.align &&
			   fill == o.fill && outline == o.outline && shadow == o.shadow;
	}
};

struct TextVertex {
	glm::vec2 pos;          // normalized device coordinates
	glm::vec2 texCoord;     // atlas UV
};

/* Per text block: the colors, and the distance-field parameters (see text.frag) */
struct TextPushConstants {
	alignas(16) glm::vec4 fill;
	alignas(16) glm::vec4 outline;
	alignas(16) glm::vec4 shadow;
	alignas(16) glm::vec4 sdf;  // x: distance-field value per atlas texel, y: outline width (texels), zw: shadow offset (UV)
};

struct TextMaker {
	/* ---- Atlas parameters (in atlas texels = pixels of the glyphs at BASE_SIZE) ---- */
	static constexpr float BASE_SIZE = 48.0f;       // em size the glyphs are rendered at
	static constexpr int   SDF_PADDING = 8;         // distance field around each glyph: covers outline + shadow
	static constexpr int   ATLAS_WIDTH = 2048;
	static constexpr int   GLYPH_GAP = 4;           // empty texels between glyphs (the shadow lookup is offset)
	static constexpr float OUTLINE_WIDTH = 2.0f;
	static constexpr float SHADOW_OFFSET = 3.0f;    // down and to the right

	/* Glyph of a face: atlas rectangle, and quad relative to the pen position on the baseline (at BASE_SIZE) */
	struct Glyph {
		glm::vec2 uv0, uv1;
		glm::vec2 p0, p1;
		float advance;
	};
	struct Face {
		std::string file;
		std::vector<unsigned char> ttf;     // kept: stb_truetype reads it for the kerning
		stbtt_fontinfo info;
		float scale;                        // font units -> pixels at BASE_SIZE
		float ascent, lineHeight;           // at BASE_SIZE
		std::unordered_map<uint32_t, Glyph> glyphs;
	};
	struct Block {
		std::string text;
		TextStyle style;
		TextAnchor anchor;
		glm::vec2 offset;
		uint32_t start = 0, count = 0;      // range of indices in the mesh
	};

	BaseProject *BP = nullptr;
	int screenW = 0, screenH = 0;
	RenderPass *targetRP = nullptr;

	VertexDescriptor VD;
	DescriptorSetLayout DSL;
	Pipeline P;
	Texture atlas;
	int atlasHeight = 0;
	VkDescriptorSet DS = VK_NULL_HANDLE;

	std::vector<Face> faces;
	std::map<int, Block> blocks;

	// CPU copy of the text mesh, rebuilt only when the text changes, and its version
	std::vector<TextVertex> vertices;
	std::vector<uint32_t> indices;
	bool meshMustUpdate = false;
	uint64_t meshVersion = 0;
	// Per frame-in-flight GPU copies of the mesh (persistently mapped)
	struct FrameMesh {
		HostBuffer vb, ib;
		uint64_t version = ~0ull;
	};
	std::vector<FrameMesh> frameMeshes;

	/* The text is drawn inside the render pass RP (normally the final render pass of the application) */
	void init(BaseProject *bp, int width, int height, RenderPass *RP, const std::vector<std::string> &fontFiles);
	void resizeScreen(int width, int height);
	/* Creates or replaces text block `id`. Cheap when nothing changed (the mesh is rebuilt only on changes) */
	void print(int id, const std::string &text, const TextStyle &style,
			   TextAnchor anchor = TextAnchor::TOP_LEFT, glm::vec2 offset = {0.0f, 0.0f});
	void removeText(int id);
	void removeAllText();

	void pipelinesAndDescriptorSetsInit();
	void pipelinesAndDescriptorSetsCleanup();
	void localCleanup();
	/* Records the draw calls of the text, inside the target render pass */
	void draw(VkCommandBuffer commandBuffer, int frameIndex);

private:
	void buildAtlas(const std::vector<std::string> &fontFiles);
	int faceIndex(const std::string &file) const;
	const Glyph *glyph(const Face &f, uint32_t codepoint) const;
	void createTextMesh();
};


#ifdef TEXTMAKER_IMPLEMENTATION

/* Next code point of a UTF-8 string (invalid sequences give '?') */
static uint32_t nextCodepoint(const std::string &s, size_t &i) {
	unsigned char c = (unsigned char)s[i++];
	int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
	if(c >= 0x80 && extra == 0) return '?';     // stray continuation byte
	uint32_t cp = extra == 0 ? c : c & (0x3F >> extra);
	for(int k = 0; k < extra; k++) {
		if(i >= s.size() || ((unsigned char)s[i] & 0xC0) != 0x80) return '?';
		cp = (cp << 6) | ((unsigned char)s[i++] & 0x3F);
	}
	return cp;
}

void TextMaker::init(BaseProject *bp, int width, int height, RenderPass *RP, const std::vector<std::string> &fontFiles) {
	BP = bp;
	screenW = width;
	screenH = height;
	targetRP = RP;

	VD.init(BP, {
		{.binding = 0, .stride = sizeof(TextVertex), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX}
	}, {
		{.binding = 0, .location = 0, .format = VK_FORMAT_R32G32_SFLOAT, .offset = offsetof(TextVertex, pos),      .size = sizeof(glm::vec2), .usage = OTHER},
		{.binding = 0, .location = 1, .format = VK_FORMAT_R32G32_SFLOAT, .offset = offsetof(TextVertex, texCoord), .size = sizeof(glm::vec2), .usage = UV}
	});
	DSL.init(BP, {
		{.binding = 0, .type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .flags = VK_SHADER_STAGE_FRAGMENT_BIT, .count = 1}
	});
	P.init(BP, &VD, "shaders/overlay/text.vert.spv", "shaders/overlay/text.frag.spv", {&DSL},
		   {{.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT, .offset = 0, .size = sizeof(TextPushConstants)}});
	P.setCompareOp(VK_COMPARE_OP_ALWAYS);	// the text is always on top of the scene
	P.setCullMode(VK_CULL_MODE_NONE);
	P.setTransparency(true);
	P.setDepthWrite(false);				// the scene depth is read-only in the final pass

	buildAtlas(fontFiles);
	frameMeshes.resize(MAX_FRAMES_IN_FLIGHT);

	BP->DPSZs.texturesInPool += 1;
	BP->DPSZs.setsInPool += 1;
}

/* Renders the distance field of every glyph of every font and packs them in rows ("shelves") into one
 * texture, ATLAS_WIDTH wide and as tall as needed */
void TextMaker::buildAtlas(const std::vector<std::string> &fontFiles) {
	struct Pending { int face; uint32_t cp; unsigned char *sdf; int w, h, x, y; };
	std::vector<Pending> pending;

	// Printable ASCII and Latin-1 (accented letters)
	std::vector<uint32_t> charset;
	for(uint32_t c = 32; c < 127; c++) charset.push_back(c);
	for(uint32_t c = 160; c < 256; c++) charset.push_back(c);

	const float distPerTexel = 128.0f / SDF_PADDING;   // 0.5 on the outline, 0 at SDF_PADDING texels outside
	for(const std::string &file : fontFiles) {
		Face f;
		f.file = file;
		std::vector<char> data = readFile(file);
		f.ttf.assign(data.begin(), data.end());
		if(!stbtt_InitFont(&f.info, f.ttf.data(), stbtt_GetFontOffsetForIndex(f.ttf.data(), 0))) {
			throw std::runtime_error("TextMaker: cannot read the font " + file);
		}
		f.scale = stbtt_ScaleForMappingEmToPixels(&f.info, BASE_SIZE);
		int ascent, descent, lineGap;
		stbtt_GetFontVMetrics(&f.info, &ascent, &descent, &lineGap);
		f.ascent = ascent * f.scale;
		f.lineHeight = (ascent - descent + lineGap) * f.scale;
		faces.push_back(std::move(f));
	}
	for(int fi = 0; fi < (int)faces.size(); fi++) {
		Face &f = faces[fi];
		for(uint32_t cp : charset) {
			if(stbtt_FindGlyphIndex(&f.info, (int)cp) == 0) continue;     // not in the font
			int adv, lsb;
			stbtt_GetCodepointHMetrics(&f.info, (int)cp, &adv, &lsb);
			Pending p{fi, cp, nullptr, 0, 0, 0, 0};
			p.sdf = stbtt_GetCodepointSDF(&f.info, f.scale, (int)cp, SDF_PADDING, 128, distPerTexel,
										 &p.w, &p.h, &p.x, &p.y);
			Glyph g{};
			g.advance = adv * f.scale;
			g.p0 = {(float)p.x, (float)p.y};                 // stb's offsets: from the pen on the baseline
			g.p1 = {(float)(p.x + p.w), (float)(p.y + p.h)};
			f.glyphs[cp] = g;
			pending.push_back(p);
		}
	}

	// Shelf packing, tallest glyphs first so the rows waste little space
	std::vector<Pending *> order;
	for(Pending &p : pending) if(p.sdf != nullptr) order.push_back(&p);
	std::sort(order.begin(), order.end(), [](const Pending *a, const Pending *b) { return a->h > b->h; });
	int x = GLYPH_GAP, y = GLYPH_GAP, rowH = 0;
	std::vector<glm::ivec2> pos(pending.size());
	for(Pending *p : order) {
		if(x + p->w + GLYPH_GAP > ATLAS_WIDTH) {
			x = GLYPH_GAP;
			y += rowH + GLYPH_GAP;
			rowH = 0;
		}
		pos[p - pending.data()] = {x, y};
		x += p->w + GLYPH_GAP;
		rowH = std::max(rowH, p->h);
	}
	atlasHeight = (y + rowH + GLYPH_GAP + 3) & ~3;

	// RGBA texture (the upload path takes 4 bytes per texel): the distance in R, 0 = far outside elsewhere
	std::vector<stbi_uc> pixels((size_t)ATLAS_WIDTH * atlasHeight * 4, 0);
	for(size_t i = 0; i < pending.size(); i++) {
		Pending &p = pending[i];
		if(p.sdf == nullptr) continue;     // e.g. the space: nothing to draw
		for(int r = 0; r < p.h; r++)
			for(int c = 0; c < p.w; c++)
				pixels[(((size_t)(pos[i].y + r)) * ATLAS_WIDTH + pos[i].x + c) * 4] = p.sdf[r * p.w + c];
		Glyph &g = faces[p.face].glyphs[p.cp];
		g.uv0 = {(float)pos[i].x / ATLAS_WIDTH, (float)pos[i].y / atlasHeight};
		g.uv1 = {(float)(pos[i].x + p.w) / ATLAS_WIDTH, (float)(pos[i].y + p.h) / atlasHeight};
		stbtt_FreeSDF(p.sdf, nullptr);
	}

	// A distance field is data, not a color: linear UNORM. Clamped, no anisotropy (the text faces the camera)
	atlas.BP = BP;
	atlas.imgs = 1;
	const stbi_uc *layers[1] = {pixels.data()};
	atlas.uploadPixels(layers, ATLAS_WIDTH, atlasHeight, VK_FORMAT_R8G8B8A8_UNORM);
	atlas.createTextureImageView(VK_FORMAT_R8G8B8A8_UNORM);
	atlas.createTextureSampler(VK_FILTER_LINEAR, VK_FILTER_LINEAR,
							   VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
							   VK_SAMPLER_MIPMAP_MODE_LINEAR, VK_FALSE, 1.0f);
	std::cout << "Text atlas: " << faces.size() << " fonts, " << pending.size() << " glyphs, "
			  << ATLAS_WIDTH << "x" << atlasHeight << "\n";
}

int TextMaker::faceIndex(const std::string &file) const {
	for(int i = 0; i < (int)faces.size(); i++) {
		if(faces[i].file == file) return i;
	}
	return -1;
}

const TextMaker::Glyph *TextMaker::glyph(const Face &f, uint32_t codepoint) const {
	auto it = f.glyphs.find(codepoint);
	if(it == f.glyphs.end()) it = f.glyphs.find('?');
	return it == f.glyphs.end() ? nullptr : &it->second;
}

void TextMaker::resizeScreen(int width, int height) {
	screenW = width;
	screenH = height;
	meshMustUpdate = true;
}

void TextMaker::print(int id, const std::string &text, const TextStyle &style, TextAnchor anchor, glm::vec2 offset) {
	auto old = blocks.find(id);
	if(old != blocks.end()) {
		const Block &B = old->second;
		if(B.text == text && B.style == style && B.anchor == anchor && B.offset == offset) {
			return;     // nothing changed
		}
	}
	if(faceIndex(style.font) < 0) {
		std::cout << "TextMaker: font " << style.font << " was not loaded (pass it to init)\n";
		return;
	}
	blocks[id] = {text, style, anchor, offset};
	meshMustUpdate = true;
}

void TextMaker::removeText(int id) {
	if(blocks.erase(id) > 0) {
		meshMustUpdate = true;
	}
}

void TextMaker::removeAllText() {
	if(!blocks.empty()) {
		blocks.clear();
		meshMustUpdate = true;
	}
}

/* Lays out every block in pixels (x right, y down), then converts to normalized device coordinates */
void TextMaker::createTextMesh() {
	vertices.clear();
	indices.clear();
	for(auto &[id, B] : blocks) {
		const Face &f = faces[faceIndex(B.style.font)];
		const float k = B.style.size / BASE_SIZE;      // atlas texels -> screen pixels

		// Lines and their widths (with kerning), in pixels
		std::vector<std::vector<uint32_t>> lines(1);
		for(size_t i = 0; i < B.text.size();) {
			uint32_t cp = nextCodepoint(B.text, i);
			if(cp == '\n') lines.emplace_back();
			else lines.back().push_back(cp);
		}
		std::vector<float> lineW(lines.size(), 0.0f);
		float blockW = 0.0f;
		for(size_t l = 0; l < lines.size(); l++) {
			for(size_t j = 0; j < lines[l].size(); j++) {
				const Glyph *g = glyph(f, lines[l][j]);
				if(g == nullptr) continue;
				lineW[l] += g->advance * k;
				if(j + 1 < lines[l].size())
					lineW[l] += stbtt_GetCodepointKernAdvance(&f.info, (int)lines[l][j], (int)lines[l][j + 1]) * f.scale * k;
			}
			blockW = std::max(blockW, lineW[l]);
		}
		const float lineH = f.lineHeight * k;
		const float blockH = lineH * lines.size();

		// Top-left corner of the block: the anchor's point of the block on the anchor's point of the screen
		const int a = (int)B.anchor;
		const glm::vec2 rel((a % 3) * 0.5f, (a / 3) * 0.5f);       // 0, 0.5, 1 along x and y
		const glm::vec2 topLeft = rel * glm::vec2(screenW, screenH) + B.offset - rel * glm::vec2(blockW, blockH);
		const float alignF = B.style.align == TextAlign::LEFT ? 0.0f : B.style.align == TextAlign::CENTER ? 0.5f : 1.0f;

		B.start = (uint32_t)indices.size();
		for(size_t l = 0; l < lines.size(); l++) {
			float penX = topLeft.x + (blockW - lineW[l]) * alignF;
			const float baseY = topLeft.y + l * lineH + f.ascent * k;
			for(size_t j = 0; j < lines[l].size(); j++) {
				const Glyph *g = glyph(f, lines[l][j]);
				if(g == nullptr) continue;
				if(g->p1.x > g->p0.x) {     // the space has no quad
					const glm::vec2 q0 = glm::vec2(penX, baseY) + g->p0 * k;
					const glm::vec2 q1 = glm::vec2(penX, baseY) + g->p1 * k;
					const uint32_t v = (uint32_t)vertices.size();
					auto ndc = [&](float px, float py) { return glm::vec2(px / screenW * 2.0f - 1.0f, py / screenH * 2.0f - 1.0f); };
					vertices.push_back({ndc(q0.x, q0.y), {g->uv0.x, g->uv0.y}});
					vertices.push_back({ndc(q1.x, q0.y), {g->uv1.x, g->uv0.y}});
					vertices.push_back({ndc(q0.x, q1.y), {g->uv0.x, g->uv1.y}});
					vertices.push_back({ndc(q1.x, q1.y), {g->uv1.x, g->uv1.y}});
					indices.insert(indices.end(), {v, v + 1, v + 2, v + 1, v + 2, v + 3});
				}
				penX += g->advance * k;
				if(j + 1 < lines[l].size())
					penX += stbtt_GetCodepointKernAdvance(&f.info, (int)lines[l][j], (int)lines[l][j + 1]) * f.scale * k;
			}
		}
		B.count = (uint32_t)indices.size() - B.start;
	}
	meshVersion++;
}

void TextMaker::pipelinesAndDescriptorSetsInit() {
	P.create(targetRP);
	DS = BP->allocateDescriptorSet(&DSL, {atlas.getViewAndSampler()});
	meshMustUpdate = true;
}

void TextMaker::pipelinesAndDescriptorSetsCleanup() {
	P.cleanup();
	DS = VK_NULL_HANDLE;	// released with the descriptor pool
}

void TextMaker::localCleanup() {
	atlas.cleanup();
	for(auto &fm : frameMeshes) {
		BP->destroyHostBuffer(fm.vb);
		BP->destroyHostBuffer(fm.ib);
	}
	DSL.cleanup();
	VD.cleanup();
	P.destroy();
}

void TextMaker::draw(VkCommandBuffer commandBuffer, int frameIndex) {
	if(meshMustUpdate) {
		createTextMesh();
		meshMustUpdate = false;
	}
	if(indices.empty()) {
		return;
	}

	// Upload the current mesh in the buffers of this frame, if they are outdated.
	// The GPU has already finished using them (the fence of this frame has been waited for).
	FrameMesh &fm = frameMeshes[frameIndex];
	if(fm.version != meshVersion) {
		VkDeviceSize vbSize = vertices.size() * sizeof(TextVertex);
		VkDeviceSize ibSize = indices.size() * sizeof(uint32_t);
		if(fm.vb.size < vbSize) {
			BP->destroyHostBuffer(fm.vb);
			fm.vb = BP->createHostBuffer(std::max<VkDeviceSize>(vbSize * 2, 4096), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
		}
		if(fm.ib.size < ibSize) {
			BP->destroyHostBuffer(fm.ib);
			fm.ib = BP->createHostBuffer(std::max<VkDeviceSize>(ibSize * 2, 4096), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
		}
		memcpy(fm.vb.mapped, vertices.data(), vbSize);
		memcpy(fm.ib.mapped, indices.data(), ibSize);
		fm.version = meshVersion;
	}

	P.bind(commandBuffer);
	VkDeviceSize offset = 0;
	vkCmdBindVertexBuffers(commandBuffer, 0, 1, &fm.vb.buffer, &offset);
	vkCmdBindIndexBuffer(commandBuffer, fm.ib.buffer, 0, VK_INDEX_TYPE_UINT32);
	vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, P.pipelineLayout, 0, 1, &DS, 0, nullptr);

	// The atlas stores 128 + distance * (128 / SDF_PADDING) in 0..255: in the shader's 0..1 units,
	// one texel of distance is (128 / SDF_PADDING) / 255
	const glm::vec4 sdf((128.0f / SDF_PADDING) / 255.0f, OUTLINE_WIDTH,
						SHADOW_OFFSET / ATLAS_WIDTH, SHADOW_OFFSET / atlasHeight);
	for(auto &[id, B] : blocks) {
		if(B.count == 0) continue;
		TextPushConstants pc{B.style.fill, B.style.outline, B.style.shadow, sdf};
		vkCmdPushConstants(commandBuffer, P.pipelineLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
		vkCmdDrawIndexed(commandBuffer, B.count, 1, B.start, 0, 0);
	}
}
#endif
