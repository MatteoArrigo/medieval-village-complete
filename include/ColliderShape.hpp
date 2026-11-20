#pragma once

#include <btBulletDynamicsCommon.h>
#include <string>
#include <vector>
#include "modules/Starter.hpp"		// Model (and the GLM configuration used everywhere)

/* How a static collider is built from the triangles of its model (the "shape" key of the "collider" component):
 *  - Mesh:      the actual triangles, unchanged (terrain, walkable surfaces, hand-made collision meshes)
 *  - Box:       one box around the whole model, aligned to its local axes
 *  - Hull:      one convex hull around the whole model, simplified to a few dozen vertices
 *  - Parts:     one tight box around each separate piece of the model (each plank, pole, log...), combined
 *               in a compound shape: it follows open and concave structures (fences, sheds, scaffolds)
 *  - HullParts: one simplified convex hull around each separate piece (groups of barrels, buckets)
 * A "piece" is a connected group of triangles: models built from separate planks/poles split naturally. */
enum class ColliderShape { Mesh, Box, Hull, Parts, HullParts };

/** Parses a shape name ("mesh", "box", "hull", "parts", "hull_parts"); returns false if unknown */
bool parseColliderShape(const std::string &name, ColliderShape &shape);
const char *colliderShapeName(ColliderShape shape);

/**
 * Builds a convex collision shape (any shape but Mesh) from the triangles of a model, scaled by `scale`
 * (signed: a negative component mirrors the model). Every Bullet shape created (the result and, for compounds,
 * its children) is appended to `owned`: the caller deletes them when the physics world is destroyed.
 * Returns nullptr if the model has no triangles.
 */
btCollisionShape *buildConvexCollider(const Model *model, ColliderShape shape, const glm::vec3 &scale,
                                      std::vector<btCollisionShape *> &owned);
