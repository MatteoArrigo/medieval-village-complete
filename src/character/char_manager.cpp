#include "character/char_manager.hpp"
#include "render/FrameData.hpp"

void CharManager::updateAnimations(float deltaT, Scene &SC, bool hidePlayer) {
	// Conversion from the coordinate system of the character models (Mixamo: centimeters, Z up)
	static const glm::mat4 AdaptMat =
		glm::scale(glm::mat4(1.0f), glm::vec3(0.01f)) *
		glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(1.0f,0.0f,0.0f));
	const float SpeedUpAnimFact = 0.85f;

	for (const std::shared_ptr<Character> &C : characters) {
		AnimBlender* AB = C->getAnimBlender();
		// updated the animation
		AB->Advance(deltaT * SpeedUpAnimFact);
		if (C->getInstances().empty()) continue;	// nothing to draw: no need to sample the skeleton

		// Skeletal Sampling
		SkeletalAnimation* SKA = C->getSkeletalAnimation();
		SKA->Sample(*AB);
		std::vector<glm::mat4> *TMsp = SKA->getTransformMatrices();
		int nJoints = std::min<int>((int)TMsp->size(), MAX_JOINTS);
		for (Instance* I : C->getInstances()) {
			GPUJoint *J = SC.getJoints(I);
			if (J == nullptr) {
				std::cout << "ERROR: Unknown technique for character: " << *(I->TIp->T->id) << "\n";
				continue;
			}
			glm::mat4 W = I->Wm * AdaptMat;
			if(hidePlayer && *(I->TIp->T->id) == "CharPBR" && *(I->id) == "player")
				// If view mode is "first person", the player is moved underground to make it invisible
				// Note: For it to work, the player must be rendered with PBR with exact id "player"
				// Theoretical Note: the translation changing the word matrix must be applied to the left
				    // as is must be the last transform to be applied in the world matrix
				W = glm::translate(glm::mat4(1), glm::vec3(0.0f, -100.0f, 0.0f)) * W;
			for(int im = 0; im < nJoints; im++) {
				J[im].model = W * (*TMsp)[im];
				J[im].normal = glm::inverse(glm::transpose(J[im].model));
			}
			SC.setJointsCount(I, nJoints);
		}
	}
}
