#include "render/DebugLines.hpp"
#include <algorithm>

void DebugLines::init(BaseProject *bp) {
	BP = bp;
	VD.init(bp, {
		{.binding = 0, .stride = sizeof(Vertex), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX}
	}, {
		{.binding = 0, .location = 0, .format = VK_FORMAT_R32G32B32_SFLOAT, .offset = offsetof(Vertex, pos),   .size = sizeof(glm::vec3), .usage = POSITION},
		{.binding = 0, .location = 1, .format = VK_FORMAT_R32G32B32_SFLOAT, .offset = offsetof(Vertex, color), .size = sizeof(glm::vec3), .usage = COLOR}
	});
	VkPushConstantRange pc{.stageFlags = VK_SHADER_STAGE_VERTEX_BIT, .offset = 0, .size = sizeof(PushConstants)};
	for(Pipeline *P : {&Pvisible, &Phidden}) {
		P->init(bp, &VD, "shaders/overlay/debugLines.vert.spv", "shaders/overlay/debugLines.frag.spv", {}, {pc});
		P->setTopology(VK_PRIMITIVE_TOPOLOGY_LINE_LIST);
		P->setCullMode(VK_CULL_MODE_NONE);
	}
	Pvisible.setCompareOp(VK_COMPARE_OP_LESS_OR_EQUAL);		// in front of the scene
	Phidden.setCompareOp(VK_COMPARE_OP_GREATER);				// behind / under the scene
	// Translucent faces: blended, hidden by the scene, no depth write (see the class comment)
	Pfaces.init(bp, &VD, "shaders/overlay/debugLines.vert.spv", "shaders/overlay/debugLines.frag.spv", {}, {pc});
	Pfaces.setTopology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
	Pfaces.setCullMode(VK_CULL_MODE_NONE);					// seen from inside and outside
	Pfaces.setCompareOp(VK_COMPARE_OP_LESS_OR_EQUAL);
	Pfaces.setTransparency(true);
	Pfaces.setDepthWrite(false);

	buffers.resize(MAX_FRAMES_IN_FLIGHT);
	counts.assign(MAX_FRAMES_IN_FLIGHT, 0);
	for(auto &b : buffers) b = BP->createHostBuffer(sizeof(Vertex) * MAX_VERTICES, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
	vertices.reserve(MAX_VERTICES);
	faceBuffers.resize(MAX_FRAMES_IN_FLIGHT);
	faceGroups.assign(MAX_FRAMES_IN_FLIGHT, {});
	for(auto &b : faceBuffers) b = BP->createHostBuffer(sizeof(Vertex) * MAX_FACE_VERTICES, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
	faceVertices.reserve(MAX_FACE_VERTICES);
}

void DebugLines::pipelinesAndDescriptorSetsInit(RenderPass *mainRP) {
	Pvisible.create(mainRP);
	Phidden.create(mainRP);
	Pfaces.create(mainRP);
}

void DebugLines::pipelinesAndDescriptorSetsCleanup() {
	Pvisible.cleanup();
	Phidden.cleanup();
	Pfaces.cleanup();
}

void DebugLines::localCleanup() {
	for(auto &b : buffers) BP->destroyHostBuffer(b);
	buffers.clear();
	for(auto &b : faceBuffers) BP->destroyHostBuffer(b);
	faceBuffers.clear();
	Pfaces.destroy();
	Pvisible.destroy();
	Phidden.destroy();
	VD.cleanup();
}

void DebugLines::addLine(const glm::vec3 &a, const glm::vec3 &b, const glm::vec3 &color) {
	if(vertices.size() + 2 > MAX_VERTICES) return;		// (debug only: extra lines are dropped)
	vertices.push_back({a, color});
	vertices.push_back({b, color});
}

const int DebugLines::EDGES[12][2] = {
	{0, 1}, {2, 3}, {0, 2}, {1, 3},		// near rectangle
	{4, 5}, {6, 7}, {4, 6}, {5, 7},		// far rectangle
	{0, 4}, {1, 5}, {2, 6}, {3, 7}		// sides
};

void DebugLines::frustumCorners(const glm::mat4 &viewPrj, glm::vec3 c[8]) {
	/* In DOUBLE precision: with a perspective projection (near 0.1, far 500) the inverse in float is badly
	 * conditioned at depth 1, the far plane: w comes from the difference of two almost equal numbers, and a
	 * wrong w moves the far corners towards or away from the world ORIGIN, not along their view rays. The far
	 * end of the drawn frustum was then hundreds of units off (corners at y ~500 instead of 7 +- 207), and its
	 * sides diverged at a wrong angle, so the lines did not match the culling. The input is the float matrix
	 * used by the culling, so these are exactly the corners of the culled volume. */
	glm::dmat4 inv = glm::inverse(glm::dmat4(viewPrj));
	for(int i = 0; i < 8; i++) {
		glm::dvec4 ndc((i & 1) ? 1.0 : -1.0, (i & 2) ? 1.0 : -1.0, (i & 4) ? 1.0 : 0.0, 1.0);
		glm::dvec4 w = inv * ndc;
		c[i] = glm::vec3(glm::dvec3(w) / w.w);
	}
}

void DebugLines::addFrustum(const glm::mat4 &viewPrj, const glm::vec3 &color) {
	glm::vec3 c[8];
	frustumCorners(viewPrj, c);
	for(auto &e : EDGES) addLine(c[e[0]], c[e[1]], color);
}

void DebugLines::addFrustumSlice(const glm::mat4 &viewPrj, float y, const glm::vec3 &color) {
	glm::vec3 c[8];
	frustumCorners(viewPrj, c);
	// The cross-section of a convex volume with a plane is the convex polygon whose vertices are the points
	// where the volume's edges cross the plane
	std::vector<glm::vec3> pts;
	for(auto &e : EDGES) {
		float da = c[e[0]].y - y, db = c[e[1]].y - y;
		if((da < 0.0f) != (db < 0.0f)) {
			float t = da / (da - db);
			pts.push_back(c[e[0]] + t * (c[e[1]] - c[e[0]]));
		}
	}
	if(pts.size() < 3) return;
	// Convex polygon: its vertices in angular order around their centroid
	glm::vec3 center(0.0f);
	for(auto &p : pts) center += p;
	center /= (float)pts.size();
	std::sort(pts.begin(), pts.end(), [&](const glm::vec3 &a, const glm::vec3 &b) {
		return atan2(a.z - center.z, a.x - center.x) < atan2(b.z - center.z, b.x - center.x);
	});
	for(size_t i = 0; i < pts.size(); i++) addLine(pts[i], pts[(i + 1) % pts.size()], color);
}

void DebugLines::addFrustumFaces(const glm::mat4 &viewPrj, const glm::vec3 &color, float alpha) {
	if(faceVertices.size() + 36 > MAX_FACE_VERTICES) return;
	glm::vec3 c[8];
	frustumCorners(viewPrj, c);
	// The 6 faces, each a quad of corners (index bits: x 1, y 2, z 4), split into 2 triangles
	static const int quads[6][4] = {
		{0, 1, 3, 2}, {4, 5, 7, 6},		// near, far
		{0, 2, 6, 4}, {1, 3, 7, 5},		// x = -1, x = +1
		{0, 1, 5, 4}, {2, 3, 7, 6}		// y = -1, y = +1
	};
	Face f{glm::vec4(1.0f, 1.0f, 1.0f, alpha), (uint32_t)faceVertices.size(), 36};
	for(auto &q : quads) {
		for(int k : {0, 1, 2, 0, 2, 3}) faceVertices.push_back({c[q[k]], color});
	}
	pendingFaces.push_back(f);
}

void DebugLines::upload(int frameIndex) {
	faceGroups[frameIndex] = pendingFaces;
	if(!faceVertices.empty()) memcpy(faceBuffers[frameIndex].mapped, faceVertices.data(), sizeof(Vertex) * faceVertices.size());
	counts[frameIndex] = (uint32_t)vertices.size();
	if(!vertices.empty()) memcpy(buffers[frameIndex].mapped, vertices.data(), sizeof(Vertex) * vertices.size());
}

void DebugLines::draw(VkCommandBuffer commandBuffer, int frameIndex, const glm::mat4 &viewPrj) {
	VkDeviceSize offset = 0;
	// Translucent faces first: the lines are then drawn over them
	if(!faceGroups[frameIndex].empty()) {
		Pfaces.bind(commandBuffer);
		vkCmdBindVertexBuffers(commandBuffer, 0, 1, &faceBuffers[frameIndex].buffer, &offset);
		for(const Face &f : faceGroups[frameIndex]) {
			PushConstants pc{viewPrj, f.tint};
			vkCmdPushConstants(commandBuffer, Pfaces.pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(PushConstants), &pc);
			vkCmdDraw(commandBuffer, f.count, 1, f.first, 0);
		}
	}
	if(counts[frameIndex] == 0) return;
	vkCmdBindVertexBuffers(commandBuffer, 0, 1, &buffers[frameIndex].buffer, &offset);
	// Visible parts first (full color), then the hidden ones (dimmed). The order matters because the pipelines
	// also WRITE depth: drawn first, the hidden pass would store the lines' own depth, and the visible pass
	// (LESS_OR_EQUAL) would then pass everywhere on the lines and cover them. In this order the visible pass
	// writes only where the lines are in front, and there the hidden pass (GREATER) fails against them.
	for(int pass = 0; pass < 2; pass++) {
		Pipeline &P = pass == 0 ? Pvisible : Phidden;
		PushConstants pc{viewPrj, glm::vec4(glm::vec3(pass == 0 ? 1.0f : HIDDEN_TINT), 1.0f)};
		P.bind(commandBuffer);
		vkCmdPushConstants(commandBuffer, P.pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(PushConstants), &pc);
		vkCmdDraw(commandBuffer, counts[frameIndex], 1, 0, 0);
	}
}
