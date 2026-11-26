#include "systems/CharacterSystem.hpp"
#include "render/FrameData.hpp"
#include "PhysicsWorld.hpp"

int CharacterSystem::init(World &world, const AssetLibrary &assets) {
    int result = 0;
    world.each<CharacterComponent>([&](Entity e, CharacterComponent &cc) {
        if (result != 0) return;
        // Animation clips: one asset file each
        anims.emplace_back(cc.animations.size());
        std::vector<Animations> &clips = anims.back();
        for (size_t i = 0; i < cc.animations.size(); i++) {
            AssetFile *af = assets.assetFile(cc.animations[i]);
            if (af == nullptr) {
                std::cout << "Character " << cc.name << ": animation asset " << cc.animations[i] << " not found\n";
                result = -1;
                return;
            }
            clips[i].init(*af);
        }

        // Segment i plays clip i between its two keyframes
        std::vector<AnimBlendSegment> segments(cc.segments.size());
        for (size_t i = 0; i < cc.segments.size(); ++i) {
            segments[i] = {cc.segments[i].x, cc.segments[i].y, 0.0f, static_cast<int>(i)};
        }
        auto ab = std::make_shared<AnimBlender>();
        ab->init(segments);
        auto SKA = std::make_shared<SkeletalAnimation>();
        SKA->init(clips.data(), (int)clips.size(), cc.baseTrack);

        auto charac = std::make_shared<Character>(cc.name, world.position(e), ab, SKA, cc.states);
        if (!cc.dialogues.empty()) {
            std::vector<std::string> dialogues = cc.dialogues;
            for (auto &d : dialogues) d = wrapText(d, 25);
            charac->setDialogues(dialogues);
        }
        charac->setEntity(e);
        cc.character = charac;
        characters.push_back(charac);
        std::cout << "Character " << cc.name << " created on entity " << world.id(e) << "\n";
    });
    return result;
}

std::shared_ptr<Character> CharacterSystem::getNearestCharacter(const glm::vec3& playerPos) const {
    std::shared_ptr<Character> nearest = nullptr;
    float minDist = maxDistance;
    for (const auto& charac : characters) {
        float dist = glm::distance(charac->getPosition(), playerPos);
        if (dist < minDist && charac->getCurrentState() == "Idle") {
            minDist = dist;
            nearest = charac;
        }
    }
    return nearest;
}

void CharacterSystem::updateAnimations(float deltaT, World &world, Renderer &renderer, Entity hidden) {
	const glm::mat4 &AdaptMat = adaptMatrix();

	for (const std::shared_ptr<Character> &C : characters) {
		AnimBlender* AB = C->getAnimBlender();
		// updated the animation
		AB->Advance(deltaT * ANIMATION_SPEED);
		RenderComponent *rc = world.get<RenderComponent>(C->getEntity());
		if (rc == nullptr || rc->parts.empty()) continue;	// nothing to draw: no need to sample the skeleton

		// Skeletal Sampling
		SkeletalAnimation* SKA = C->getSkeletalAnimation();
		SKA->Sample(*AB);
		// Foot IK (the player): the feet on the floor under them, after the animation
		if (footIK != nullptr && C->getEntity() == footIKEntity)
			footIK->apply(*SKA, world.transform(C->getEntity()) * AdaptMat, *footIKPhysics, footIKPhysics->isPlayerGrounded(), deltaT);
		std::vector<glm::mat4> *TMsp = SKA->getTransformMatrices();
		int nJoints = std::min<int>((int)TMsp->size(), MAX_JOINTS);

		glm::mat4 W = world.transform(C->getEntity()) * AdaptMat;
		if (C->getEntity() == hidden)
			// E.g. the player in first-person view: moved underground to make it invisible
			// Theoretical Note: the translation changing the word matrix must be applied to the left
			    // as is must be the last transform to be applied in the world matrix
			W = glm::translate(glm::mat4(1), glm::vec3(0.0f, -100.0f, 0.0f)) * W;
		for (const RenderPart &part : rc->parts) {
			GPUJoint *J = renderer.joints(part.object);
			if (J == nullptr) {
				std::cout << "ERROR: the material of character " << C->getName() << " is not skinned\n";
				continue;
			}
			for(int im = 0; im < nJoints; im++) {
				J[im].model = W * (*TMsp)[im];
				J[im].normal = glm::inverse(glm::transpose(J[im].model));
			}
			renderer.setJointsCount(part.object, nJoints);
		}
	}
}

const glm::mat4 &CharacterSystem::adaptMatrix() {
	// Conversion from the coordinate system of the character models (Mixamo: centimeters, Z up)
	static const glm::mat4 AdaptMat =
		glm::scale(glm::mat4(1.0f), glm::vec3(0.01f)) *
		glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(1.0f,0.0f,0.0f));
	return AdaptMat;
}

glm::vec3 CharacterSystem::jointWorldPosition(Character &character, const World &world, int node) {
	glm::vec3 p = character.getSkeletalAnimation()->jointPosition(node);
	return glm::vec3(world.transform(character.getEntity()) * adaptMatrix() * glm::vec4(p, 1.0f));
}

void CharacterSystem::cleanup() {
    for (auto &clips : anims) {
        for (auto &a : clips) a.cleanup();
    }
}

void CharacterSystem::advanceAnimations(float deltaT) {
	for(const std::shared_ptr<Character> &C : characters) C->getAnimBlender()->Advance(deltaT * ANIMATION_SPEED);
}
