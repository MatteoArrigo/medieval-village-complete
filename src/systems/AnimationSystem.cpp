#include "systems/AnimationSystem.hpp"
#include "render/FrameData.hpp"

#include <algorithm>
#include <functional>
#include <cstring>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace {

/** Reads a float accessor (VEC3 / VEC4 / SCALAR / MAT4) of a tinygltf model; false if it is not made of floats */
bool readFloats(const tinygltf::Model &m, int accessorIndex, int components, std::vector<float> &out) {
	if(accessorIndex < 0) return false;
	const tinygltf::Accessor &a = m.accessors[accessorIndex];
	if(a.componentType != TINYGLTF_COMPONENT_TYPE_FLOAT || a.bufferView < 0) return false;
	const tinygltf::BufferView &bv = m.bufferViews[a.bufferView];
	const unsigned char *data = m.buffers[bv.buffer].data.data() + bv.byteOffset + a.byteOffset;
	const size_t stride = bv.byteStride ? bv.byteStride : components * sizeof(float);
	out.resize(a.count * components);
	for(size_t i = 0; i < a.count; i++) {
		memcpy(&out[i * components], data + i * stride, components * sizeof(float));
	}
	return true;
}

/** The rig of one entity, from the asset file of its first render part with a node. Nullptr (and a message) on errors */
std::shared_ptr<AnimationRig> buildRig(const World &world, Entity e, const AnimationComponent &ac,
									   const RenderComponent &rc, const AssetLibrary &assets) {
	const AssetFile *file = nullptr;
	for(const RenderPart &part : rc.parts) {
		if(!assets.modelNode(part.model).empty() && assets.modelAssetFile(part.model)) {
			file = assets.modelAssetFile(part.model);
			break;
		}
	}
	if(file == nullptr) {
		std::cout << "animation of '" << world.id(e) << "': its models come from no glTF node\n";
		return nullptr;
	}
	const tinygltf::Model &m = *const_cast<AssetFile *>(file)->getGLTFmodel();
	auto rig = std::make_shared<AnimationRig>();
	const size_t N = m.nodes.size();

	// ---- hierarchy and rest pose
	rig->parent.assign(N, -1);
	for(size_t i = 0; i < N; i++) {
		for(int c : m.nodes[i].children) rig->parent[c] = (int)i;
	}
	std::function<void(int)> visit = [&](int n) {
		rig->order.push_back(n);
		for(int c : m.nodes[n].children) visit(c);
	};
	for(size_t i = 0; i < N; i++) if(rig->parent[i] < 0) visit((int)i);
	rig->hasMatrix.resize(N);
	rig->restMatrix.resize(N);
	rig->restT.resize(N);
	rig->restR.resize(N);
	rig->restS.resize(N);
	for(size_t i = 0; i < N; i++) {
		const tinygltf::Node &n = m.nodes[i];
		rig->hasMatrix[i] = n.matrix.size() == 16;
		if(rig->hasMatrix[i]) {
			glm::mat4 M;
			for(int k = 0; k < 16; k++) M[k / 4][k % 4] = (float)n.matrix[k];		// column-major, as glm
			rig->restMatrix[i] = M;
		}
		rig->restT[i] = n.translation.size() == 3 ? glm::vec3(n.translation[0], n.translation[1], n.translation[2]) : glm::vec3(0.0f);
		rig->restR[i] = n.rotation.size() == 4 ? glm::quat((float)n.rotation[3], (float)n.rotation[0], (float)n.rotation[1], (float)n.rotation[2]) : glm::quat(1, 0, 0, 0);
		rig->restS[i] = n.scale.size() == 3 ? glm::vec3(n.scale[0], n.scale[1], n.scale[2]) : glm::vec3(1.0f);
	}

	// ---- the clip
	const tinygltf::Animation *clip = nullptr;
	for(const auto &a : m.animations) {
		if(ac.clip.empty() || a.name == ac.clip) { clip = &a; break; }
	}
	if(clip == nullptr) {
		std::cout << "animation of '" << world.id(e) << "': no clip \"" << ac.clip << "\" in its glTF file\n";
		return nullptr;
	}
	for(const auto &ch : clip->channels) {
		AnimationRig::Channel c;
		c.node = ch.target_node;
		if(ch.target_path == "translation") c.path = 0;
		else if(ch.target_path == "rotation") c.path = 1;
		else if(ch.target_path == "scale") c.path = 2;
		else continue;		// morph target weights: not supported
		const tinygltf::AnimationSampler &s = clip->samplers[ch.sampler];
		c.step = s.interpolation == "STEP";
		const bool cubic = s.interpolation == "CUBICSPLINE";
		const int comps = c.path == 1 ? 4 : 3;
		std::vector<float> values;
		if(!readFloats(m, s.input, 1, c.times) || !readFloats(m, s.output, comps, values)) {
			std::cout << "animation of '" << world.id(e) << "': non-float keys (quantized clips are not supported)\n";
			return nullptr;
		}
		// CUBICSPLINE stores (in-tangent, value, out-tangent) per key: the values are used, interpolated linearly
		const size_t stride = cubic ? 3 : 1, offset = cubic ? 1 : 0;
		for(size_t k = 0; k < c.times.size(); k++) {
			const float *v = &values[((k * stride) + offset) * comps];
			c.values.push_back(comps == 4 ? glm::vec4(v[0], v[1], v[2], v[3]) : glm::vec4(v[0], v[1], v[2], 0.0f));
		}
		if(!c.times.empty()) rig->duration = std::max(rig->duration, c.times.back());
		rig->channels.push_back(std::move(c));
	}

	// ---- skins
	for(const auto &s : m.skins) {
		AnimationRig::Skin skin;
		skin.joints = s.joints;
		std::vector<float> ib;
		skin.inverseBind.assign(s.joints.size(), glm::mat4(1.0f));
		if(s.inverseBindMatrices >= 0 && readFloats(m, s.inverseBindMatrices, 16, ib)) {
			for(size_t j = 0; j < s.joints.size(); j++) skin.inverseBind[j] = glm::make_mat4(&ib[j * 16]);
		}
		rig->skins.push_back(std::move(skin));
	}

	// ---- the parts: node (by name) and skin
	for(const RenderPart &part : rc.parts) {
		AnimationRig::Part p;
		const std::string &nodeName = assets.modelNode(part.model);
		if(!nodeName.empty() && assets.modelAssetFile(part.model) == file) {
			for(size_t i = 0; i < N; i++) if(m.nodes[i].name == nodeName) { p.node = (int)i; break; }
			if(p.node < 0) std::cout << "animation of '" << world.id(e) << "': no node " << nodeName << "\n";
			else p.skin = m.nodes[p.node].skin;
		}
		rig->parts.push_back(p);
	}
	rig->global.assign(N, glm::mat4(1.0f));
	return rig;
}

/** Value of a channel at time t (clamped to its keys) */
glm::vec4 sample(const AnimationRig::Channel &c, float t, bool rotation) {
	if(c.times.size() == 1 || t <= c.times.front()) return c.values.front();
	if(t >= c.times.back()) return c.values.back();
	const size_t k = std::upper_bound(c.times.begin(), c.times.end(), t) - c.times.begin();	// first key after t
	const float t0 = c.times[k - 1], t1 = c.times[k];
	if(c.step) return c.values[k - 1];
	const float f = (t - t0) / std::max(t1 - t0, 1e-6f);
	if(rotation) {
		const glm::vec4 &a = c.values[k - 1], &b = c.values[k];
		glm::quat q = glm::slerp(glm::quat(a.w, a.x, a.y, a.z), glm::quat(b.w, b.x, b.y, b.z), f);
		return glm::vec4(q.x, q.y, q.z, q.w);
	}
	return glm::mix(c.values[k - 1], c.values[k], f);
}

/** Moves the rigid parts to the nodes' current transforms */
void placeParts(World &world, Entity e, RenderComponent &rc, const AnimationRig &rig) {
	for(size_t i = 0; i < rc.parts.size() && i < rig.parts.size(); i++) {
		const AnimationRig::Part &p = rig.parts[i];
		if(p.node >= 0 && p.skin < 0) rc.parts[i].local = rig.global[p.node];
	}
	world.markDirty(e);
}

/** Writes the joints of the skinned parts: entity transform * joint's global transform * inverse bind matrix */
void writeJoints(World &world, Entity e, RenderComponent &rc, AnimationRig &rig, Renderer &renderer) {
	const glm::mat4 &W = world.transform(e);
	for(size_t i = 0; i < rc.parts.size() && i < rig.parts.size(); i++) {
		const AnimationRig::Part &p = rig.parts[i];
		if(p.skin < 0) continue;
		GPUJoint *J = renderer.joints(rc.parts[i].object);
		if(J == nullptr) {
			if(!rig.warned) std::cout << "animation of '" << world.id(e) << "': a skinned model has a material that is not skinned\n";
			rig.warned = true;
			continue;
		}
		const AnimationRig::Skin &skin = rig.skins[p.skin];
		const int n = std::min<int>((int)skin.joints.size(), MAX_JOINTS);
		for(int j = 0; j < n; j++) {
			J[j].model = W * rig.global[skin.joints[j]] * skin.inverseBind[j];
			J[j].normal = glm::inverse(glm::transpose(J[j].model));
		}
		renderer.setJointsCount(rc.parts[i].object, n);
	}
	rig.jointsWritten = true;
}

}	// namespace

void AnimationRig::evaluate(float t) {
	const size_t N = parent.size();
	std::vector<glm::vec3> T = restT, S = restS;
	std::vector<glm::quat> R = restR;
	for(const Channel &c : channels) {
		const glm::vec4 v = sample(c, t, c.path == 1);
		if(c.path == 0) T[c.node] = glm::vec3(v);
		else if(c.path == 1) R[c.node] = glm::normalize(glm::quat(v.w, v.x, v.y, v.z));
		else S[c.node] = glm::vec3(v);
	}
	for(int n : order) {
		const glm::mat4 local = hasMatrix[n] ? restMatrix[n]
			: glm::translate(glm::mat4(1.0f), T[n]) * glm::mat4_cast(R[n]) * glm::scale(glm::mat4(1.0f), S[n]);
		global[n] = parent[n] >= 0 ? global[parent[n]] * local : local;
	}
	(void)N;
}

bool AnimationSystem::init(World &world, const AssetLibrary &assets) {
	bool ok = true;
	int n = 0;
	world.each<AnimationComponent>([&](Entity e, AnimationComponent &ac) {
		RenderComponent *rc = world.get<RenderComponent>(e);
		if(rc == nullptr) {
			std::cout << "animation of '" << world.id(e) << "': the entity has no render component\n";
			ok = false;
			return;
		}
		ac.rig = buildRig(world, e, ac, *rc, assets);
		if(!ac.rig) { ok = false; return; }
		// Start pose: the end for a toggle that starts active (e.g. a chest that starts open)
		ac.time = (ac.mode == AnimationComponent::Mode::Toggle && world.active(e)) ? ac.rig->duration : 0.0f;
		ac.rig->evaluate(ac.time);
		placeParts(world, e, *rc, *ac.rig);
		world.clearDirty(e);		// not a move: the RenderSystem creates the objects at this pose
		n++;
	});
	std::cout << "Animated entities: " << n << "\n";
	return ok;
}

/** The clip time after deltaT: looping, or playing towards the end while the entity is active and back to the start
 *  while it is not (a door opening and closing) */
static float nextTime(const World &world, Entity e, const AnimationComponent &ac, float deltaT) {
	const AnimationRig &rig = *ac.rig;
	if(ac.mode == AnimationComponent::Mode::Loop)
		return world.active(e) && rig.duration > 0.0f ? std::fmod(ac.time + deltaT * ac.speed, rig.duration) : ac.time;
	const float target = world.active(e) ? rig.duration : 0.0f;
	const float step = deltaT * ac.speed;
	return ac.time < target ? std::min(target, ac.time + step) : std::max(target, ac.time - step);
}

void AnimationSystem::update(World &world, Renderer &renderer, float deltaT) {
	world.each<AnimationComponent>([&](Entity e, AnimationComponent &ac) {
		if(!ac.rig) return;
		AnimationRig &rig = *ac.rig;
		RenderComponent &rc = *world.get<RenderComponent>(e);
		const float before = ac.time;
		ac.time = nextTime(world, e, ac, deltaT);
		const bool changed = ac.time != before;
		if(changed) {
			rig.evaluate(ac.time);
			placeParts(world, e, rc, rig);
		}
		// Skinned parts: their joints include the entity transform, so they are written also when it moved
		if(changed || !rig.jointsWritten || world.isDirty(e)) writeJoints(world, e, rc, rig, renderer);
	});
}

std::vector<std::pair<Entity, float>> AnimationSystem::times(World &world) {
	std::vector<std::pair<Entity, float>> t;
	world.each<AnimationComponent>([&](Entity e, AnimationComponent &ac) { if(ac.rig) t.emplace_back(e, ac.time); });
	return t;
}

void AnimationSystem::setTimes(World &world, const std::vector<std::pair<Entity, float>> &times) {
	for(const auto &[e, t] : times) {
		AnimationComponent *ac = world.get<AnimationComponent>(e);
		if(ac == nullptr || !ac->rig) continue;
		ac->time = t;
		ac->rig->evaluate(t);
		placeParts(world, e, *world.get<RenderComponent>(e), *ac->rig);
		ac->rig->jointsWritten = false;		// the next update() writes the skinned parts' joints
	}
}

void AnimationSystem::advance(World &world, float deltaT) {
	world.each<AnimationComponent>([&](Entity e, AnimationComponent &ac) {
		if(ac.rig) ac.time = nextTime(world, e, ac, deltaT);
	});
}
