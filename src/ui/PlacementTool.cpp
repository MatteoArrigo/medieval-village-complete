#include "ui/PlacementTool.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>
#include <imgui.h>
#include <json.hpp>
#include <glm/gtx/euler_angles.hpp>

#include "ViewControls.hpp"
#include "PhysicsWorld.hpp"
#include "scene/Components.hpp"
#include "render/Renderer.hpp"
#include "render/DebugLines.hpp"
#include "scene/Assets.hpp"
#include <cstring>

namespace {
const float HUGE_RADIUS = 40.0f;		// bigger objects (terrain, water, far hills) are never picked

glm::mat4 compose(const glm::vec3 &p, const glm::vec3 &eulerDeg, const glm::vec3 &s) {
	// Same as scene.json: T * Ry * Rx * Rz * S
	return glm::translate(glm::mat4(1.0f), p) *
		   glm::eulerAngleYXZ(glm::radians(eulerDeg.y), glm::radians(eulerDeg.x), glm::radians(eulerDeg.z)) *
		   glm::scale(glm::mat4(1.0f), s);
}

void decompose(const glm::mat4 &M, glm::vec3 &p, glm::vec3 &eulerDeg, glm::vec3 &s) {
	p = glm::vec3(M[3]);
	s = glm::vec3(glm::length(glm::vec3(M[0])), glm::length(glm::vec3(M[1])), glm::length(glm::vec3(M[2])));
	glm::mat4 R(1.0f);
	for(int c = 0; c < 3; c++) R[c] = glm::vec4(glm::vec3(M[c]) / std::max(s[c], 1e-6f), 0.0f);
	float y, x, z;
	glm::extractEulerAngleYXZ(R, y, x, z);
	eulerDeg = glm::degrees(glm::vec3(x, y, z));
}

double round4(float v) {
	const double r = std::round((double)v * 1e4) / 1e4;
	return r == 0.0 ? 0.0 : r;		// no "-0.0"
}

double round6(float v) {
	const double r = std::round((double)v * 1e6) / 1e6;
	return r == 0.0 ? 0.0 : r;
}

/** One scene.json entry in the file's own style: one line, ", " and ": " separators */
std::string toLine(const nlohmann::ordered_json &j) {
	if(j.is_object()) {
		std::string s = "{";
		bool first = true;
		for(auto it = j.begin(); it != j.end(); ++it) {
			s += (first ? "" : ", ") + nlohmann::json(it.key()).dump() + ": " + toLine(it.value());
			first = false;
		}
		return s + "}";
	}
	if(j.is_array()) {
		std::string s = "[";
		for(size_t i = 0; i < j.size(); i++) s += (i ? ", " : "") + toLine(j[i]);
		return s + "]";
	}
	return j.dump();
}

/** Bounding sphere of an entity: the largest of its render objects' spheres (radius 0 if it has none) */
glm::vec4 entityBounds(World &world, const Renderer &renderer, Entity e) {
	glm::vec4 best(world.position(e), 0.0f);
	if(RenderComponent *rc = world.get<RenderComponent>(e)) {
		for(const RenderPart &p : rc->parts) {
			glm::vec4 s = renderer.objectBounds(p.object);
			if(s.w > best.w) best = s;
		}
	}
	return best;
}
}

/** The object an entity belongs to: its id without the mesh-part number ("build_bighouse_01-02.00#1" -> "build_bighouse_01.00#1") */
static std::string objectKey(const std::string &id) {
	const size_t dash = id.rfind('-');
	if(dash == std::string::npos) return id;
	size_t end = dash + 1;
	while(end < id.size() && isdigit((unsigned char)id[end])) end++;
	if(end == dash + 1 || end >= id.size() || id[end] != '.') return id;
	return id.substr(0, dash) + id.substr(end);
}

glm::vec3 PlacementTool::center() const {
	glm::vec3 c(0.0f);
	for(Entity e : group) c += glm::vec3(entityBounds(*ctx.world, *ctx.renderer, e));
	return group.empty() ? c : c / (float)group.size();
}

void PlacementTool::select(Entity e) {
	group.clear();
	if(e == NO_ENTITY) return;
	// The group: the entities of the same object with the same transform (the village's objects are one entity
	// per mesh primitive, all placed with the same transform)
	const glm::mat4 &M = ctx.world->transform(e);
	const std::string key = objectKey(ctx.world->id(e));
	for(Entity o = 0; o < ctx.world->count(); o++) {
		if(o != e && (ctx.world->get<RenderComponent>(o) == nullptr || objectKey(ctx.world->id(o)) != key)) continue;
		const glm::mat4 &N = ctx.world->transform(o);
		bool same = true;
		for(int c = 0; c < 4 && same; c++) same = glm::all(glm::lessThan(glm::abs(M[c] - N[c]), glm::vec4(1e-5f)));
		if(same) group.push_back(o);
	}
	// Placed by its glTF node (no transform keys): edit around its center, rotation and scale relative
	relative = !ctx.world->hasExplicitTransform(e);
	select0 = M;
	if(relative) {
		pivot0 = center();
		position = pivot0;
		euler = glm::vec3(0.0f);
		scale = glm::vec3(1.0f);
	} else {
		decompose(M, position, euler, scale);
	}
	groupMaterials.clear();
	for(Entity o : group) {
		if(const RenderComponent *rc = ctx.world->get<RenderComponent>(o))
			for(const RenderPart &p : rc->parts)
				if(p.material != nullptr && std::find(groupMaterials.begin(), groupMaterials.end(), p.material->index) == groupMaterials.end())
					groupMaterials.push_back(p.material->index);
	}
	materialUsers.clear();
	ctx.world->each<RenderComponent>([&](Entity, RenderComponent &rc) {
		for(const RenderPart &p : rc.parts) if(p.material != nullptr) materialUsers[p.material->index]++;
	});
	status.clear();
}

void PlacementTool::drawMaterials() {
	ImGui::Separator();
	ImGui::Text("Materials (%d)", (int)groupMaterials.size());
	for(int idx : groupMaterials) {
		Material *m = ctx.assets->allMaterials()[idx];
		auto edit = materialEdits.find(idx);
		const std::string title = m->id + (edit == materialEdits.end() ? "" : edit->second.shown ? "  *" : "  * (not shown)");
		ImGui::PushID(idx);
		if(ImGui::CollapsingHeader((title + "###mat").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
			const int users = materialUsers.count(idx) ? materialUsers[idx] : 0;
			ImGui::TextDisabled("technique %s, used by %d render part%s", m->technique->name.c_str(), users, users == 1 ? "" : "s (all change)");
			ImGui::PushItemWidth(-ImGui::GetFontSize() * 7.0f);
			for(const TechniqueParam &P : m->technique->params) {
				float *v = &m->params[0].x + P.offset;
				const bool color = P.size == 3 && (P.name.rfind("diffuse", 0) == 0 || P.name.rfind("specular", 0) == 0 ||
												   P.name.rfind("emissive", 0) == 0 || P.name.find("olor") != std::string::npos);
				const float before[4] = {v[0], P.size > 1 ? v[1] : 0.0f, P.size > 2 ? v[2] : 0.0f, P.size > 3 ? v[3] : 0.0f};
				bool c;
				if(color) c = ImGui::ColorEdit3(P.name.c_str(), v, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR);
				else c = ImGui::DragScalarN(P.name.c_str(), ImGuiDataType_Float, v, P.size, 0.005f, nullptr, nullptr, "%.4f");
				if(c) {
					if(edit == materialEdits.end()) {
						// the value before this change, for every param: the original of the whole material
						MaterialEdit me;
						for(int k = 0; k < 4; k++) me.original[k] = m->params[k];
						for(int k = 0; k < P.size; k++) (&me.original[0].x)[P.offset + k] = before[k];
						edit = materialEdits.emplace(idx, me).first;
					}
					edit->second.shown = false;
				}
			}
			ImGui::PopItemWidth();
			ImGui::BeginDisabled(edit == materialEdits.end());
			if(ImGui::Button("Show")) {
				ctx.renderer->setMaterial(idx, &m->params[0].x);
				edit->second.shown = true;
				status = "material " + m->id + " loaded on the GPU";
			}
			if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Loads the factors on the GPU: the scene shows them");
			ImGui::SameLine();
			if(ImGui::Button("Reset")) {
				for(int k = 0; k < 4; k++) m->params[k] = edit->second.original[k];
				ctx.renderer->setMaterial(idx, &m->params[0].x);
				materialEdits.erase(edit);
			}
			ImGui::EndDisabled();
		}
		ImGui::PopID();
	}
}

void PlacementTool::apply() {
	// relative: rotate / scale around the center at selection, then move that center to `position`
	const glm::mat4 M = relative ? compose(position, euler, scale) * glm::translate(glm::mat4(1.0f), -pivot0) * select0
								 : compose(position, euler, scale);
	for(Entity e : group) {
		if(!edited.count(e)) edited[e] = Edit{ctx.world->transform(e)};
		ctx.world->setTransform(e, M);
	}
}

Entity PlacementTool::pick(float mouseX, float mouseY) const {
	// Ray through the pixel, from the camera the image is rendered from (Vulkan clip space: y down, z in [0, 1])
	const ImVec2 size = ImGui::GetIO().DisplaySize;
	const glm::vec2 ndc(2.0f * mouseX / size.x - 1.0f, 2.0f * mouseY / size.y - 1.0f);
	const glm::mat4 inv = glm::inverse(ctx.view->getViewPrj());
	glm::vec4 a = inv * glm::vec4(ndc, 0.0f, 1.0f), b = inv * glm::vec4(ndc, 1.0f, 1.0f);
	const glm::vec3 origin = glm::vec3(a) / a.w, dir = glm::normalize(glm::vec3(b) / b.w - origin);

	// The object with the nearest triangle under the mouse. The bounding spheres only select the candidates: the
	// nearest sphere center is not the nearest object (a small dandelion lies inside the spheres of the stall
	// or the logs behind it, whose centers can be nearer along the ray). Animated characters are tested by their
	// sphere: their CPU mesh is the bind pose, not what is drawn
	Entity best = NO_ENTITY;
	float bestT = 1e30f;
	ctx.world->each<RenderComponent>([&](Entity e, RenderComponent &rc) {
		if(ctx.world->get<PlayerComponent>(e) != nullptr) return;
		const bool posed = ctx.world->get<CharacterComponent>(e) != nullptr || ctx.world->get<AnimationComponent>(e) != nullptr;
		for(const RenderPart &p : rc.parts) {
			const glm::vec4 s = ctx.renderer->objectBounds(p.object);
			if(s.w <= 0.0f || s.w > HUGE_RADIUS) continue;
			const glm::vec3 oc = glm::vec3(s) - origin;
			const float tca = glm::dot(oc, dir);
			if(glm::dot(oc, oc) - tca * tca > s.w * s.w || tca + s.w < 0.0f) continue;
			float t = posed ? tca : rayMesh(p, origin, dir);
			if(t >= 0.0f && t < bestT) { bestT = t; best = e; }
		}
	});
	return best;
}

float PlacementTool::rayMesh(const RenderPart &part, const glm::vec3 &origin, const glm::vec3 &dir) const {
	const Model *m = ctx.assets != nullptr ? ctx.assets->model(part.model) : nullptr;
	if(m == nullptr || m->indices.size() < 3 || m->vertices.empty()) return -1.0f;
	// In the model's space: the same t along the ray (the direction is transformed, not normalized)
	const glm::mat4 inv = glm::inverse(ctx.renderer->objectModel(part.object));
	const glm::vec3 o = glm::vec3(inv * glm::vec4(origin, 1.0f)), d = glm::vec3(inv * glm::vec4(dir, 0.0f));
	const uint32_t stride = m->VD->Bindings[0].stride, offset = m->VD->Position.offset;
	auto position = [&](uint32_t i) {
		glm::vec3 v;
		memcpy(&v, &m->vertices[(size_t)i * stride + offset], sizeof(glm::vec3));
		return v;
	};
	float best = -1.0f;
	for(size_t i = 0; i + 2 < m->indices.size(); i += 3) {		// Moller-Trumbore, both faces
		const glm::vec3 a = position(m->indices[i]), e1 = position(m->indices[i + 1]) - a, e2 = position(m->indices[i + 2]) - a;
		const glm::vec3 pv = glm::cross(d, e2);
		const float det = glm::dot(e1, pv);
		if(std::fabs(det) < 1e-12f) continue;
		const glm::vec3 tv = o - a;
		const float u = glm::dot(tv, pv) / det;
		if(u < 0.0f || u > 1.0f) continue;
		const glm::vec3 qv = glm::cross(tv, e1);
		const float v = glm::dot(d, qv) / det;
		if(v < 0.0f || u + v > 1.0f) continue;
		const float t = glm::dot(e2, qv) / det;
		if(t > 0.0f && (best < 0.0f || t < best)) best = t;
	}
	return best;
}

Entity PlacementTool::nearestToPlayer() const {
	const glm::vec3 p = ctx.physics->getPlayerPosition();
	Entity best = NO_ENTITY;
	float bestD = 1e30f;
	ctx.world->each<RenderComponent>([&](Entity e, RenderComponent &) {
		if(ctx.world->get<PlayerComponent>(e) != nullptr) return;
		const glm::vec4 s = entityBounds(*ctx.world, *ctx.renderer, e);
		if(s.w > HUGE_RADIUS) return;
		const float d = glm::distance(p, glm::vec3(s));
		if(d < bestD) { bestD = d; best = e; }
	});
	return best;
}

void PlacementTool::snapToGround() {
	if(relative) {
		status = "not for node-placed objects (their pivot is their center)";
		return;
	}
	// From a bit above the pivot (the bottom of the imported objects): a ray starting inside the object's own
	// (old) collider does not hit it, so the hit is what is below the object
	float hitY;
	if(ctx.physics->rayDown(position + glm::vec3(0.0f, 0.3f, 0.0f), 100.0f, hitY)) {
		position.y = hitY;
		apply();
		status = "snapped";
	} else {
		status = "nothing below";
	}
}

std::string PlacementTool::transformJson() const {
	// The entity's actual transform (for a node-placed selection the edited values are relative)
	glm::vec3 p, r, s;
	decompose(ctx.world->transform(group[0]), p, r, s);
	char buf[256];
	snprintf(buf, sizeof(buf), "\"translate\": [%.4f, %.4f, %.4f], \"eulerAngles\": [%.3f, %.3f, %.3f], \"scale\": [%.4f, %.4f, %.4f]",
			 p.x, p.y, p.z, r.x, r.y, r.z, s.x, s.y, s.z);
	return buf;
}

bool PlacementTool::saveToScene(int &entities, int &materials, int &files) {
	entities = materials = files = 0;
	if(edited.empty() && materialEdits.empty()) return true;
	const char *src = getenv("CG_SCENE_SOURCE");
	const std::string source = src ? src : "../assets/scene.json";
	auto localOf = [](const std::string &f) { return f.substr(0, f.size() - 5) + ".local.json"; };
	const std::vector<std::string> paths = {source, localOf(source), "assets/scene.json", "assets/scene.local.json"};

	std::map<std::string, Entity> byId;
	for(const auto &[e, _] : edited) byId[ctx.world->id(e)] = e;
	std::map<std::string, const Material *> matById;
	for(const auto &[idx, _] : materialEdits) {
		const Material *m = ctx.assets->allMaterials()[idx];
		matById[m->id] = m;
	}
	std::set<std::string> found, foundMat;
	for(const std::string &file : paths) {
		std::ifstream in(file);
		if(!in.is_open()) continue;
		std::vector<std::string> lines;
		for(std::string l; std::getline(in, l);) lines.push_back(l);
		in.close();
		bool changed = false;
		bool inEntities = false, inMaterials = false;	// ids are unique only within a section: an asset file can have an entity's id
		for(std::string &l : lines) {
			if(l.find("\"entities\": [") != std::string::npos) { inEntities = true; continue; }
			if(l.find("\"materials\": [") != std::string::npos) { inMaterials = true; continue; }
			if((inEntities || inMaterials) && l.find_first_not_of(" \t") != std::string::npos && l[l.find_first_not_of(" \t")] == ']')
				inEntities = inMaterials = false;
			if(!inEntities && !inMaterials) continue;
			const size_t start = l.find("{\"id\": \"");
			if(start == std::string::npos) continue;
			std::string body = l.substr(start);
			const bool comma = !body.empty() && body.back() == ',';
			if(comma) body.pop_back();
			nlohmann::ordered_json j;
			try { j = nlohmann::ordered_json::parse(body); } catch(...) { continue; }
			if(inMaterials) {
				auto mit = matById.find(j.value("id", ""));
				if(mit == matById.end()) continue;
				const Material &m = *mit->second;
				// the "params" of the material: the keys it already has (in their order) and the ones that differ from the default
				nlohmann::ordered_json params = j.contains("params") && j["params"].is_object() ? j["params"] : nlohmann::ordered_json::object();
				const float *v = &m.params[0].x;
				for(const TechniqueParam &P : m.technique->params) {
					bool differs = false;
					for(int k = 0; k < P.size; k++) differs |= std::fabs(v[P.offset + k] - P.defaults[k]) > 1e-6f;
					if(!differs && !params.contains(P.name)) continue;
					if(P.size == 1) params[P.name] = round6(v[P.offset]);
					else {
						nlohmann::ordered_json arr = nlohmann::ordered_json::array();
						for(int k = 0; k < P.size; k++) arr.push_back(round6(v[P.offset + k]));
						params[P.name] = arr;
					}
				}
				j["params"] = params;
				l = l.substr(0, start) + toLine(j) + (comma ? "," : "");
				changed = true;
				foundMat.insert(mit->first);
				continue;
			}
			auto it = byId.find(j.value("id", ""));
			if(it == byId.end()) continue;
			glm::vec3 p, r, s;
			decompose(ctx.world->transform(it->second), p, r, s);
			// id first, then the transform keys, then the rest as it was
			nlohmann::ordered_json out;
			out["id"] = j["id"];
			out["translate"] = {round4(p.x), round4(p.y), round4(p.z)};
			if(glm::length(r) > 1e-4f) out["eulerAngles"] = {round4(r.x), round4(r.y), round4(r.z)};
			if(glm::length(s - glm::vec3(1.0f)) > 1e-4f) out["scale"] = {round4(s.x), round4(s.y), round4(s.z)};
			for(auto k = j.begin(); k != j.end(); ++k) {
				const std::string &key = k.key();
				if(key == "id" || key == "translate" || key == "eulerAngles" || key == "scale" ||
				   key == "transform" || key == "quaternion") continue;
				out[key] = k.value();
			}
			l = l.substr(0, start) + toLine(out) + (comma ? "," : "");
			changed = true;
			found.insert(it->first);
		}
		if(changed) {
			std::ofstream o(file);
			if(!o.is_open()) return false;
			for(const std::string &l : lines) o << l << "\n";
			files++;
		}
	}
	entities = (int)found.size();
	materials = (int)foundMat.size();
	return true;
}

void PlacementTool::draw() {
	if(!visible) return;
	const ImGuiIO &io = ImGui::GetIO();
	// Right-click in the scene (not over a window): select the object under the cursor
	if(!io.WantCaptureMouse && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) select(pick(io.MousePos.x, io.MousePos.y));

	ImGui::SetNextWindowPos(ImVec2(10.0f, 60.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(400.0f, 520.0f), ImGuiCond_FirstUseEver);
	if(!ImGui::Begin("Placement", &visible)) {
		ImGui::End();
		return;
	}
	ImGui::TextDisabled("Right-click an object in the scene to select it");
	if(ImGui::Button("Nearest to the player")) select(nearestToPlayer());
	ImGui::SameLine();
	if(ImGui::Button("Deselect")) group.clear();

	ImGui::SetNextItemWidth(-FLT_MIN);
	ImGui::InputTextWithHint("##filter", "filter ids (e.g. sc_ or barrel)", filter, sizeof(filter));
	if(filter[0] && ImGui::BeginListBox("##ids", ImVec2(-FLT_MIN, ImGui::GetTextLineHeightWithSpacing() * 6))) {
		int shown = 0;
		for(Entity e = 0; e < ctx.world->count() && shown < 200; e++) {
			const std::string &id = ctx.world->id(e);
			if(id.find(filter) == std::string::npos || ctx.world->get<RenderComponent>(e) == nullptr) continue;
			const bool sel = !group.empty() && group[0] == e;
			if(ImGui::Selectable(id.c_str(), sel)) select(e);
			shown++;
		}
		ImGui::EndListBox();
	}

	ImGui::Separator();
	if(group.empty()) {
		ImGui::TextDisabled("No selection");
	} else {
		ImGui::Text("%s", ctx.world->id(group[0]).c_str());
		if(group.size() > 1) {
			ImGui::SameLine();
			ImGui::TextDisabled("+ %d with the same transform", (int)group.size() - 1);
			if(ImGui::IsItemHovered()) {
				std::string ids;
				for(Entity e : group) ids += ctx.world->id(e) + "\n";
				ImGui::SetTooltip("%s", ids.c_str());
			}
		}
		if(relative) {
			ImGui::TextDisabled("placed by its mesh: position = its center,");
			ImGui::TextDisabled("rotation and scale relative to the selection");
		}
		bool changed = false;
		ImGui::PushItemWidth(-ImGui::GetFontSize() * 5.0f);
		changed |= ImGui::DragFloat3("position", &position.x, 0.02f, 0.0f, 0.0f, "%.3f");
		changed |= ImGui::DragFloat3("rotation", &euler.x, 0.5f, -360.0f, 360.0f, "%.1f");
		if(ImGui::IsItemHovered()) ImGui::SetTooltip("Degrees around X, Y, Z (applied Z, then X, then Y), as scene.json's eulerAngles");
		float uniform = scale.y;
		if(ImGui::DragFloat("scale", &uniform, 0.005f, 0.01f, 100.0f, "%.3f")) {
			const float k = uniform / std::max(scale.y, 1e-4f);
			scale *= k;
			changed = true;
		}
		ImGui::PopItemWidth();
		if(changed) apply();

		if(ImGui::Button("Snap to ground")) snapToGround();
		if(ImGui::IsItemHovered()) ImGui::SetTooltip("Drops the object on what is below its pivot (terrain or another collider)");
		ImGui::SameLine();
		if(ImGui::Button("Revert")) {
			for(Entity e : group) {
				auto it = edited.find(e);
				if(it != edited.end()) { ctx.world->setTransform(e, it->second.original); edited.erase(it); }
			}
			select(group[0]);
		}
		ImGui::SameLine();
		if(ImGui::Button("Copy as JSON")) {
			ImGui::SetClipboardText(transformJson().c_str());
			status = "transform copied";
		}
		drawMaterials();
	}

	ImGui::Separator();
	ImGui::Text("Edited entities: %d, materials: %d", (int)edited.size(), (int)materialEdits.size());
	ImGui::BeginDisabled(edited.empty() && materialEdits.empty());
	if(ImGui::Button("Save edits to scene")) {
		int entities, materials, files;
		if(!saveToScene(entities, materials, files)) status = "ERROR: cannot write a scene file";
		else status = std::to_string(entities) + (entities == 1 ? " entity" : " entities") + ", " + std::to_string(materials) +
					  (materials == 1 ? " material" : " materials") + " saved (" +
					  std::to_string(files) + (files == 1 ? " file" : " files: the source scene and the build's copy") + ")";
	}
	ImGui::EndDisabled();
	if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
		ImGui::SetTooltip("Rewrites the lines of the edited entities (translate, eulerAngles, scale) and materials (params) in the source scene\n"
						  "(../assets/scene.json, or CG_SCENE_SOURCE) and in the build's copy, and in scene.local.json\n"
						  "for the entities that are there. Colliders follow after a restart.");
	}
	if(!status.empty()) ImGui::TextDisabled("%s", status.c_str());
	ImGui::End();
}

void PlacementTool::drawMarker(DebugLines &lines) const {
	if(!visible || group.empty()) return;
	const glm::vec3 p = relative ? center() : ctx.world->position(group[0]);
	lines.addLine(p, p + glm::vec3(1, 0, 0), glm::vec3(1.0f, 0.2f, 0.2f));
	lines.addLine(p, p + glm::vec3(0, 1, 0), glm::vec3(0.2f, 1.0f, 0.2f));
	lines.addLine(p, p + glm::vec3(0, 0, 1), glm::vec3(0.3f, 0.5f, 1.0f));
	// The group's bounding sphere, as a circle on the ground at the pivot's height
	float r = 0.0f;
	for(Entity e : group) r = std::max(r, entityBounds(*ctx.world, *ctx.renderer, e).w);
	r = std::max(r, 0.3f);
	const int N = 32;
	for(int i = 0; i < N; i++) {
		const float a0 = 6.2831853f * i / N, a1 = 6.2831853f * (i + 1) / N;
		lines.addLine(p + r * glm::vec3(std::cos(a0), 0, std::sin(a0)), p + r * glm::vec3(std::cos(a1), 0, std::sin(a1)), glm::vec3(1.0f, 0.85f, 0.1f));
	}
}
