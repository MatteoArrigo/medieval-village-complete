#include "PlayerController.hpp"

#include <cmath>
#include <algorithm>
#include <BulletCollision/CollisionDispatch/btInternalEdgeUtility.h>

namespace {

btVector3 toBt(const glm::vec3 &v) { return btVector3(v.x, v.y, v.z); }
glm::vec3 toGlm(const btVector3 &v) { return glm::vec3(v.getX(), v.getY(), v.getZ()); }

const float COS_MAX_SLOPE = std::cos(PlayerConfig::maxSlopeDeg * (float)M_PI / 180.0f);

/* Closest hit of a capsule sweep, ignoring the surfaces whose normal does not oppose the motion (the capsule
 * is moving away from them: e.g. the floor it stands on, when moving up or along it) */
struct SweepCallback : btCollisionWorld::ClosestConvexResultCallback {
	btVector3 dir;
	SweepCallback(const btVector3 &from, const btVector3 &to)
		: ClosestConvexResultCallback(from, to), dir((to - from).normalized()) {}
	btScalar addSingleResult(btCollisionWorld::LocalConvexResult &r, bool normalInWorldSpace) override {
		btVector3 n = normalInWorldSpace ? r.m_hitNormalLocal
		                                 : r.m_hitCollisionObject->getWorldTransform().getBasis() * r.m_hitNormalLocal;
		if (n.dot(dir) > -1e-4f) return 1.0f;
		return ClosestConvexResultCallback::addSingleResult(r, normalInWorldSpace);
	}
};

/* The deepest penetration of the capsule (probe) into the world: push = direction and depth to get out */
struct PenetrationCallback : btCollisionWorld::ContactResultCallback {
	const btCollisionObject *me;
	btVector3 push{0, 0, 0};
	float depth = 0.0f;
	explicit PenetrationCallback(const btCollisionObject *m) : me(m) {}
	btScalar addSingleResult(btManifoldPoint &cp, const btCollisionObjectWrapper *a, int, int,
	                         const btCollisionObjectWrapper *b, int partId1, int index1) override {
		// Contact with a triangle of a mesh (B): on an internal edge, use the faces' normal instead of the
		// edge's one (needs the mesh's btTriangleInfoMap, see PhysicsWorld::addStaticCollider)
		if (a->getCollisionObject() == me) btAdjustInternalEdgeContacts(cp, b, a, partId1, index1);
		float d = cp.getDistance();
		if (d >= 0.0f || -d <= depth) return 0;
		// m_normalWorldOnB points from B to A: towards the capsule if the capsule is A
		btVector3 n = (a->getCollisionObject() == me) ? cp.m_normalWorldOnB : -cp.m_normalWorldOnB;
		depth = -d;
		push = n;
		return 0;
	}
};

} // namespace

void PlayerController::init(btCollisionWorld *w, const glm::vec3 &spawn, bool fly) {
	world = w;
	flyMode = fly;
	shape = new btCapsuleShape(PlayerConfig::capsuleRadius, PlayerConfig::capsuleHeight);
	probe.setCollisionShape(shape);
	pos = spawn;
	vel = glm::vec3(0.0f);
	grounded = false;
}

void PlayerController::cleanup() {
	delete shape;
	shape = nullptr;
	probe.setCollisionShape(nullptr);
}

void PlayerController::setInput(const glm::vec3 &direction, bool running) {
	inputDir = direction;
	inputRun = running;
}

bool PlayerController::sweep(const btVector3 &from, const btVector3 &to, float &fraction, btVector3 &normal, btVector3 &point) const {
	if ((to - from).length2() < 1e-12f) return false;
	btTransform a, b;
	a.setIdentity();
	b.setIdentity();
	a.setOrigin(from);
	b.setOrigin(to);
	SweepCallback cb(from, to);
	world->convexSweepTest(shape, a, b, cb, 0.0f);
	if (!cb.hasHit()) return false;
	fraction = cb.m_closestHitFraction;
	normal = cb.m_hitNormalWorld.normalized();
	point = cb.m_hitPointWorld;
	return true;
}

btVector3 PlayerController::slideMove(const btVector3 &start, const btVector3 &delta0, bool flattenSteep, bool *hitCeiling) const {
	btVector3 p = start, delta = delta0;
	for (int i = 0; i < PlayerConfig::maxSlideIterations; i++) {
		float len = delta.length();
		if (len < 1e-5f) break;
		float f;
		btVector3 n, cp;
		if (!sweep(p, p + delta, f, n, cp)) {
			p += delta;
			break;
		}
		// Up to the hit, keeping skinWidth from it
		btVector3 dir = delta / len;
		p += dir * std::max(0.0f, f * len - PlayerConfig::skinWidth);
		if (hitCeiling && n.getY() < -0.5f) *hitCeiling = true;
		// The rest of the move, projected on the hit plane (a steep plane is a vertical wall)
		if (flattenSteep && n.getY() < COS_MAX_SLOPE) {
			n.setY(0.0f);
			if (n.length2() < 1e-6f) break;
			n.normalize();
		}
		btVector3 rest = delta * (1.0f - f);
		rest -= n * rest.dot(n);
		if (rest.dot(delta0) <= 0.0f) break;		// it would go back: stuck in a corner
		delta = rest;
	}
	return p;
}

bool PlayerController::walkable(const btVector3 &normal, const btVector3 &point, const btVector3 &center) const {
	if (normal.getY() >= COS_MAX_SLOPE) return true;
	// On the edge of a step, the contact normal is tilted (it points to the capsule's center) although the
	// step's top face is flat: test the face just under the contact point, slightly towards the center
	btVector3 in = center - point;
	in.setY(0.0f);
	btVector3 from = point + btVector3(0, 0.05f, 0);
	if (in.length2() > 1e-8f) from += in.normalized() * 0.01f;
	btVector3 to = from - btVector3(0, 0.1f, 0);
	btCollisionWorld::ClosestRayResultCallback ray(from, to);
	world->rayTest(from, to, ray);
	return ray.hasHit() && ray.m_hitNormalWorld.getY() >= COS_MAX_SLOPE;
}

void PlayerController::recoverFromPenetration() {
	for (int i = 0; i < 4; i++) {
		btTransform t;
		t.setIdentity();
		t.setOrigin(toBt(pos));
		probe.setWorldTransform(t);
		PenetrationCallback cb(&probe);
		world->contactTest(&probe, cb);
		if (cb.depth < 0.001f) break;
		pos += toGlm(cb.push) * (cb.depth + 0.001f);
		penetrationFixes++;
	}
}

void PlayerController::moveOnGround(const btVector3 &horizontal) {
	const btVector3 start = toBt(pos);
	float f;
	btVector3 n, cp;

	// 1. Up by the step height (less under a low ceiling)
	float up = PlayerConfig::stepHeight;
	if (sweep(start, start + btVector3(0, up, 0), f, n, cp)) up = std::max(0.0f, f * up - PlayerConfig::skinWidth);
	// 2. Forward, sliding along the walls
	btVector3 moved = slideMove(start + btVector3(0, up, 0), horizontal, true);
	// 3. Down by the same height plus the snap distance: onto the floor or the step
	float down = up + PlayerConfig::snapDistance;
	if (sweep(moved, moved - btVector3(0, down, 0), f, n, cp)) {
		btVector3 landed = moved - btVector3(0, std::max(0.0f, f * down - PlayerConfig::skinWidth), 0);
		if (walkable(n, cp, landed)) {
			float dy = landed.getY() - start.getY();
			if (dy > 0.02f) stepUps++;
			else if (dy < -0.02f) snapDowns++;
			pos = toGlm(landed);
			grounded = true;
			groundNormal = toGlm(n);
			return;
		}
		// Too steep to stand on: no step-up, the slope acts as a wall at the original height
		btVector3 flat = slideMove(start, horizontal, true);
		if (sweep(flat, flat - btVector3(0, PlayerConfig::snapDistance, 0), f, n, cp)) {
			btVector3 landed2 = flat - btVector3(0, std::max(0.0f, f * PlayerConfig::snapDistance - PlayerConfig::skinWidth), 0);
			// Supported also by a steep contact it cannot slide down from (it did not sink: wedged on an edge)
			bool supported = walkable(n, cp, landed2) || landed2.getY() > start.getY() - 0.01f;
			if (supported) {
				pos = toGlm(landed2);
				grounded = true;
				groundNormal = toGlm(n);
			} else {
				pos = toGlm(flat);		// it slides down: falls from here
				grounded = false;
			}
			return;
		}
		pos = toGlm(flat);
		grounded = false;
		return;
	}
	// Nothing within reach below: walked off a ledge
	pos = toGlm(moved - btVector3(0, up, 0));
	grounded = false;
}

void PlayerController::moveInAir(const btVector3 &horizontal, float deltaTime) {
	const btVector3 start = toBt(pos);
	bool ceiling = false;
	btVector3 delta = horizontal + btVector3(0, vel.y * deltaTime, 0);
	btVector3 p = slideMove(start, delta, false, &ceiling);
	if (ceiling && vel.y > 0.0f) vel.y = 0.0f;
	// Falling but blocked (wedged between steep surfaces, e.g. on the edge of a log): less than 25% of the
	// fall was covered. Then the capsule is supported by what is under it, even if too steep to be a floor.
	float wantDy = vel.y * deltaTime, dy = p.getY() - start.getY();
	bool blocked = vel.y < 0.0f && dy > 0.25f * wantDy;
	// Falling along a steep slope (or blocked): the vertical speed is what was really covered
	if (vel.y < 0.0f && deltaTime > 0.0f) vel.y = std::max(vel.y, dy / deltaTime);
	pos = toGlm(p);

	// Landing
	if (vel.y <= 0.0f) {
		float f, d = 2.0f * PlayerConfig::skinWidth + 0.02f;
		btVector3 n, cp;
		if (sweep(p, p - btVector3(0, d, 0), f, n, cp)) {
			btVector3 landed = p - btVector3(0, std::max(0.0f, f * d - PlayerConfig::skinWidth), 0);
			if (blocked || walkable(n, cp, landed)) {
				pos = toGlm(landed);
				grounded = true;
				groundNormal = toGlm(n);
				vel.y = 0.0f;
			}
		}
	}
}

void PlayerController::update(float deltaTime) {
	if (world == nullptr || deltaTime <= 0.0f) return;
	deltaTime = std::min(deltaTime, 0.1f);		// a long frame (a hitch) does not tunnel through the walls

	recoverFromPenetration();

	if (flyMode) {
		// FLY_MODE: free 3D movement without gravity nor inertia, still colliding
		float speed = (inputRun ? PlayerConfig::runSpeed : PlayerConfig::moveSpeed) + PlayerConfig::flySpeedBonus;
		vel = inputDir * speed;
		pos = toGlm(slideMove(toBt(pos), toBt(vel * deltaTime), false));
		grounded = true;
		return;
	}

	// Horizontal velocity: smoothed towards the desired one (frame-rate independent)
	float speed = inputRun ? PlayerConfig::runSpeed : PlayerConfig::moveSpeed;
	glm::vec2 desired(inputDir.x * speed, inputDir.z * speed);
	glm::vec2 vh(vel.x, vel.z);
	float frames = deltaTime * 60.0f;
	if (glm::length(inputDir) > 0.001f) {
		float k = grounded ? PlayerConfig::groundAccel * (inputRun ? PlayerConfig::runAccelFactor : 1.0f) : PlayerConfig::airAccel;
		float alpha = 1.0f - std::pow(std::max(0.0f, 1.0f - k), frames);
		vh += (desired - vh) * alpha;
	} else if (grounded) {
		vh *= std::pow(PlayerConfig::groundDamping, frames);
	}
	vel.x = vh.x;
	vel.z = vh.y;

	// Jump (also shortly after leaving the ground)
	if (jumpRequested && (grounded || airTime <= PlayerConfig::coyoteTime)) {
		vel.y = std::sqrt(2.0f * PlayerConfig::gravity * PlayerConfig::jumpHeight);
		grounded = false;
		airTime = PlayerConfig::coyoteTime + 1.0f;		// no second jump in the air
	}
	jumpRequested = false;

	btVector3 horizontal(vel.x * deltaTime, 0.0f, vel.z * deltaTime);
	if (grounded) {
		vel.y = 0.0f;
		moveOnGround(horizontal);
	} else {
		vel.y = std::max(vel.y - PlayerConfig::gravity * deltaTime, -PlayerConfig::maxFallSpeed);
		moveInAir(horizontal, deltaTime);
	}
	if (grounded) airTime = 0.0f;
	else airTime += deltaTime;
}
