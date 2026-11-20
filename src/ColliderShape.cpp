#include "ColliderShape.hpp"

#include <BulletCollision/CollisionShapes/btShapeHull.h>
#include <unordered_map>
#include <cstring>
#include <cmath>
#include <algorithm>

bool parseColliderShape(const std::string &name, ColliderShape &shape) {
	if(name == "mesh") shape = ColliderShape::Mesh;
	else if(name == "box") shape = ColliderShape::Box;
	else if(name == "hull") shape = ColliderShape::Hull;
	else if(name == "parts") shape = ColliderShape::Parts;
	else if(name == "hull_parts") shape = ColliderShape::HullParts;
	else return false;
	return true;
}

const char *colliderShapeName(ColliderShape shape) {
	switch(shape) {
		case ColliderShape::Mesh: return "mesh";
		case ColliderShape::Box: return "box";
		case ColliderShape::Hull: return "hull";
		case ColliderShape::Parts: return "parts";
		case ColliderShape::HullParts: return "hull_parts";
	}
	return "?";
}

namespace {

// Pieces whose largest side is shorter than this are ignored by Parts/HullParts (nails, small ornaments)
constexpr float MIN_PIECE_SIZE = 0.10f;
// Minimum half thickness of a box (a flat piece would otherwise give a zero-thickness box)
constexpr float MIN_HALF_EXTENT = 0.02f;
// Hulls grow outward by their margin: kept small so that they stay tight around the model
constexpr float HULL_MARGIN = 0.01f;
// Vertices closer than this are merged when looking for pieces (GLTF splits vertices at UV seams)
constexpr float WELD_DISTANCE = 0.001f;

/* Model positions (scaled), only of the vertices used by its triangles, merged when they coincide.
 * tris holds 3 indices into points for every triangle. */
struct WeldedMesh {
	std::vector<glm::vec3> points;
	std::vector<uint32_t> tris;
};

WeldedMesh weld(const Model &model, const glm::vec3 &scale) {
	WeldedMesh wm;
	const uint32_t stride = model.VD->Bindings[0].stride;
	const uint32_t posOffset = model.VD->Position.offset;
	const size_t numVertices = model.vertices.size() / stride;

	struct KeyHash {
		size_t operator()(const glm::ivec3 &k) const {
			return ((size_t)(uint32_t)k.x * 73856093u) ^ ((size_t)(uint32_t)k.y * 19349663u) ^ ((size_t)(uint32_t)k.z * 83492791u);
		}
	};
	std::unordered_map<glm::ivec3, uint32_t, KeyHash> byKey;
	std::vector<int64_t> remap(numVertices, -1);

	wm.tris.reserve(model.indices.size());
	for(size_t i = 0; i + 2 < model.indices.size(); i += 3) {
		for(int c = 0; c < 3; c++) {
			uint32_t v = model.indices[i + c];
			if(remap[v] < 0) {
				float p[3];
				memcpy(p, &model.vertices[(size_t)v * stride + posOffset], sizeof(p));
				glm::vec3 pos = glm::vec3(p[0], p[1], p[2]) * scale;
				glm::ivec3 key(glm::round(pos / WELD_DISTANCE));
				auto it = byKey.find(key);
				if(it == byKey.end()) {
					it = byKey.emplace(key, (uint32_t)wm.points.size()).first;
					wm.points.push_back(pos);
				}
				remap[v] = it->second;
			}
			wm.tris.push_back((uint32_t)remap[v]);
		}
	}
	return wm;
}

/* Splits the welded mesh into its pieces (groups of triangles connected by shared vertices) and returns the
 * points of each piece */
std::vector<std::vector<glm::vec3>> findPieces(const WeldedMesh &wm) {
	std::vector<uint32_t> parent(wm.points.size());
	for(uint32_t i = 0; i < parent.size(); i++) parent[i] = i;
	auto find = [&](uint32_t x) {
		while(parent[x] != x) {
			parent[x] = parent[parent[x]];
			x = parent[x];
		}
		return x;
	};
	for(size_t t = 0; t < wm.tris.size(); t += 3) {
		uint32_t a = find(wm.tris[t]);
		uint32_t b = find(wm.tris[t + 1]);
		uint32_t c = find(wm.tris[t + 2]);
		parent[b] = a;
		parent[find(c)] = a;
	}
	std::unordered_map<uint32_t, size_t> pieceOf;
	std::vector<std::vector<glm::vec3>> pieces;
	for(uint32_t i = 0; i < wm.points.size(); i++) {
		uint32_t r = find(i);
		auto it = pieceOf.find(r);
		if(it == pieceOf.end()) {
			it = pieceOf.emplace(r, pieces.size()).first;
			pieces.emplace_back();
		}
		pieces[it->second].push_back(wm.points[i]);
	}
	return pieces;
}

/* Eigenvectors of a symmetric 3x3 matrix (Jacobi rotations), as the columns of the result */
glm::mat3 eigenvectors(glm::mat3 A) {
	glm::mat3 V(1.0f);
	for(int sweep = 0; sweep < 32; sweep++) {
		float off = A[0][1] * A[0][1] + A[0][2] * A[0][2] + A[1][2] * A[1][2];
		if(off < 1e-12f) break;
		for(int p = 0; p < 2; p++) {
			for(int q = p + 1; q < 3; q++) {
				if(std::fabs(A[p][q]) < 1e-12f) continue;
				float theta = (A[q][q] - A[p][p]) / (2.0f * A[p][q]);
				float t = (theta >= 0.0f ? 1.0f : -1.0f) / (std::fabs(theta) + std::sqrt(theta * theta + 1.0f));
				float c = 1.0f / std::sqrt(t * t + 1.0f), s = t * c;
				glm::mat3 J(1.0f);
				J[p][p] = c; J[q][q] = c; J[q][p] = s; J[p][q] = -s;		// GLM: J[column][row]
				A = glm::transpose(J) * A * J;
				V = V * J;
			}
		}
	}
	return V;
}

/* An oriented box: rotation (columns = box axes), center and half sizes */
struct OrientedBox {
	glm::mat3 axes;
	glm::vec3 center;
	glm::vec3 half;
	float volume() const { return 8.0f * std::max(half.x, MIN_HALF_EXTENT) * std::max(half.y, MIN_HALF_EXTENT) * std::max(half.z, MIN_HALF_EXTENT); }
};

OrientedBox fitBox(const std::vector<glm::vec3> &pts, const glm::mat3 &axes) {
	glm::vec3 lo(1e30f), hi(-1e30f);
	for(const glm::vec3 &p : pts) {
		glm::vec3 l = glm::transpose(axes) * p;
		lo = glm::min(lo, l);
		hi = glm::max(hi, l);
	}
	return {axes, axes * ((lo + hi) * 0.5f), (hi - lo) * 0.5f};
}

/* Tight box around a piece: the smallest between the box on the model's axes and the box on the principal
 * axes of the piece (rotated planks and poles) */
OrientedBox fitTightBox(const std::vector<glm::vec3> &pts) {
	OrientedBox best = fitBox(pts, glm::mat3(1.0f));
	if(pts.size() >= 3) {
		glm::vec3 mean(0.0f);
		for(const glm::vec3 &p : pts) mean += p;
		mean /= (float)pts.size();
		glm::mat3 cov(0.0f);
		for(const glm::vec3 &p : pts) {
			glm::vec3 d = p - mean;
			cov += glm::outerProduct(d, d);
		}
		glm::mat3 axes = eigenvectors(cov);
		if(glm::determinant(axes) < 0.0f) axes[2] = -axes[2];		// a proper rotation
		OrientedBox pca = fitBox(pts, axes);
		if(pca.volume() < best.volume()) best = pca;
	}
	return best;
}

btTransform boxTransform(const OrientedBox &b) {
	const glm::mat3 &R = b.axes;
	btTransform t;
	t.setBasis(btMatrix3x3(R[0][0], R[1][0], R[2][0],
	                       R[0][1], R[1][1], R[2][1],
	                       R[0][2], R[1][2], R[2][2]));
	t.setOrigin(btVector3(b.center.x, b.center.y, b.center.z));
	return t;
}

btBoxShape *makeBox(const OrientedBox &b, std::vector<btCollisionShape *> &owned) {
	glm::vec3 h = glm::max(b.half, glm::vec3(MIN_HALF_EXTENT));
	btBoxShape *box = new btBoxShape(btVector3(h.x, h.y, h.z));	// Bullet keeps the outer size, and reduces the margin of thin boxes
	owned.push_back(box);
	return box;
}

/* Convex hull of the points, simplified to the few dozen vertices that support it in a set of directions */
btConvexHullShape *makeHull(const std::vector<glm::vec3> &pts, std::vector<btCollisionShape *> &owned) {
	btConvexHullShape full;
	for(const glm::vec3 &p : pts) full.addPoint(btVector3(p.x, p.y, p.z), false);
	full.recalcLocalAabb();
	full.setMargin(0.0f);
	btShapeHull simplifier(&full);
	btConvexHullShape *hull;
	if(simplifier.buildHull(0.0f) && simplifier.numVertices() >= 4) {
		hull = new btConvexHullShape((const btScalar *)simplifier.getVertexPointer(), simplifier.numVertices(), sizeof(btVector3));
	} else {
		// Flat or degenerate piece: the simplifier finds no volume, all the points are kept
		hull = new btConvexHullShape();
		for(const glm::vec3 &p : pts) hull->addPoint(btVector3(p.x, p.y, p.z), false);
		hull->recalcLocalAabb();
	}
	hull->setMargin(HULL_MARGIN);
	hull->optimizeConvexHull();
	owned.push_back(hull);
	return hull;
}

} // namespace

btCollisionShape *buildConvexCollider(const Model *model, ColliderShape shape, const glm::vec3 &scale,
                                      std::vector<btCollisionShape *> &owned) {
	WeldedMesh wm = weld(*model, scale);
	if(wm.tris.empty()) return nullptr;

	switch(shape) {
		case ColliderShape::Box: {
			OrientedBox b = fitBox(wm.points, glm::mat3(1.0f));
			btBoxShape *box = makeBox(b, owned);
			if(glm::length(b.center) < 1e-5f) return box;
			// Off-center box: placed inside a compound
			btCompoundShape *compound = new btCompoundShape(false, 1);
			owned.push_back(compound);
			compound->addChildShape(boxTransform(b), box);
			return compound;
		}
		case ColliderShape::Hull:
			return makeHull(wm.points, owned);

		case ColliderShape::Parts:
		case ColliderShape::HullParts: {
			std::vector<std::vector<glm::vec3>> pieces = findPieces(wm);
			btCompoundShape *compound = new btCompoundShape(true, (int)pieces.size());
			owned.push_back(compound);
			for(const auto &piece : pieces) {
				OrientedBox b = fitTightBox(piece);
				if(2.0f * std::max(b.half.x, std::max(b.half.y, b.half.z)) < MIN_PIECE_SIZE) continue;
				if(shape == ColliderShape::Parts) {
					compound->addChildShape(boxTransform(b), makeBox(b, owned));
				} else {
					btTransform identity;
					identity.setIdentity();
					compound->addChildShape(identity, makeHull(piece, owned));
				}
			}
			if(compound->getNumChildShapes() == 0) {
				// Only tiny pieces: one box around everything
				OrientedBox b = fitBox(wm.points, glm::mat3(1.0f));
				compound->addChildShape(boxTransform(b), makeBox(b, owned));
			}
			return compound;
		}
		case ColliderShape::Mesh:
			break;
	}
	return nullptr;
}
