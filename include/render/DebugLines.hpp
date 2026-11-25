#pragma once

#include <vector>
#include "modules/Starter.hpp"

/*
 * DEBUG LINES: colored line segments drawn on top of the scene, in the final pass (display colors: they are not
 * tone mapped), depth-tested against the resolved scene depth, which is bound read-only there.
 * Used by the debug tools to show the frustum used for culling and the shadow map's box (see main.cpp).
 *
 * The lines are rebuilt every frame on the CPU (clear / addLine / addFrustum, then upload) and drawn with
 * one draw call, through a small pipeline of their own:
 *  - LINE_LIST topology, a vertex format with position and color;
 *  - no descriptor set: the only inputs, the view-projection matrix and a color factor, are push constants;
 *  - drawn twice, "x-ray" style, so that the depth of the lines can be read: the VISIBLE parts (depth compare
 *    LESS_OR_EQUAL) at full color, and the parts HIDDEN by the scene (GREATER), dimmed. Neither writes depth
 *    (the depth is read-only), so the two tests split every fragment of a line exactly in two. A line
 *    under the ground looks faint, a line in front of it bright. (With a single pass visible through
 *    everything, a segment hundreds of units below the ground looked painted on it, and seemed to slide
 *    over the terrain when the camera moved, because of the parallax.)
 * The FACES of the volumes can also be filled with a translucent color (addFrustumFaces): a third pipeline,
 * TRIANGLE_LIST with alpha blending, depth-tested against the scene (so the faces stop where they enter
 * the ground or a building) but WITHOUT depth write, so that the faces behind remain visible through the
 * front ones and nothing drawn later is hidden. They are drawn before the lines.
 * Each frame in flight has its own host-visible vertex buffers (lines and faces).
 *
 * Usage (like the other components of the application):
 *  init()                               in localInit
 *  pipelinesAndDescriptorSetsInit(RP)   after the final render pass has been created
 *  pipelinesAndDescriptorSetsCleanup()  on swap-chain re-creation
 *  localCleanup()                       at exit
 */
class DebugLines {
public:
	static const int MAX_VERTICES = 256;		// 2 per line
	static const int MAX_FACE_VERTICES = 256;	// 36 per volume (6 faces x 2 triangles)

	void init(BaseProject *bp);
	void pipelinesAndDescriptorSetsInit(RenderPass *mainRP);
	void pipelinesAndDescriptorSetsCleanup();
	void localCleanup();

	/** Starts a new set of lines (call every frame before adding them) */
	void clear() { vertices.clear(); faceVertices.clear(); pendingFaces.clear(); }
	void addLine(const glm::vec3 &a, const glm::vec3 &b, const glm::vec3 &color);
	/**
	 * Adds the 12 edges of the volume seen through a view-projection matrix: the corners are the
	 * corners of the Vulkan clip volume (x, y in [-1, 1], z in [0, 1]) transformed by its inverse.
	 * Works for perspective (a truncated pyramid) and orthographic (a box) projections.
	 */
	void addFrustum(const glm::mat4 &viewPrj, const glm::vec3 &color);
	/**
	 * Adds the outline of the volume's cross-section with the horizontal plane at height y: the region of
	 * that plane inside the volume (a convex polygon, empty if the plane misses it). For the culling frustum
	 * at ground height it is the "footprint": where ground-level objects are inside. The frustum's own edges
	 * are in the air or underground, so seen from above they don't show where it cuts the ground.
	 */
	void addFrustumSlice(const glm::mat4 &viewPrj, float y, const glm::vec3 &color);
	/** Fills the 6 faces of the volume with a translucent color (opacity alpha), see the class comment */
	void addFrustumFaces(const glm::mat4 &viewPrj, const glm::vec3 &color, float alpha);
	/** Copies the lines into the vertex buffer of this frame in flight */
	void upload(int frameIndex);
	/** Records the draw call (inside the final render pass); nothing if there are no lines */
	void draw(VkCommandBuffer commandBuffer, int frameIndex, const glm::mat4 &viewPrj);

private:
	struct Vertex {
		glm::vec3 pos;
		glm::vec3 color;
	};

	struct PushConstants {
		glm::mat4 viewProj;
		glm::vec4 tint;			// multiplies the color: 1 for the visible parts, dimmed for the hidden ones
	};
	static constexpr float HIDDEN_TINT = 0.3f;

	/* The 8 corners of the volume seen through viewPrj; index bits: x (1), y (2), z (4) */
	static void frustumCorners(const glm::mat4 &viewPrj, glm::vec3 c[8]);
	static const int EDGES[12][2];

	BaseProject *BP = nullptr;
	VertexDescriptor VD;
	Pipeline Pvisible, Phidden, Pfaces;
	std::vector<HostBuffer> buffers;			// lines, one per frame in flight
	std::vector<uint32_t> counts;				// vertices uploaded in each buffer
	std::vector<Vertex> vertices;				// the lines of the frame being prepared
	struct Face {
		glm::vec4 tint;							// color factor and opacity of a group of triangles
		uint32_t first, count;					// its vertices in faceVertices
	};
	std::vector<HostBuffer> faceBuffers;		// faces, one per frame in flight
	std::vector<std::vector<Face>> faceGroups;	// the groups uploaded in each buffer
	std::vector<Vertex> faceVertices;			// the triangles of the frame being prepared
	std::vector<Face> pendingFaces;
};
