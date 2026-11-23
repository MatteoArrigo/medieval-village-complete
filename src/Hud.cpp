#include "Hud.hpp"
#include <sstream>

void Hud::init(BaseProject *bp, int width, int height, RenderPass *mainRP) {
	txt.init(bp, width, height, mainRP);
}

void Hud::pipelinesAndDescriptorSetsInit() {
	txt.pipelinesAndDescriptorSetsInit();
}

void Hud::pipelinesAndDescriptorSetsCleanup() {
	txt.pipelinesAndDescriptorSetsCleanup();
}

void Hud::localCleanup() {
	txt.localCleanup();
}

void Hud::resize(int width, int height) {
	txt.resizeScreen(width, height);
}

void Hud::update(float deltaT, const std::string &viewMode,
				 const std::string *nearCharacterName, const std::string *interactionLabel, glm::vec3 playerCoords) {
	// ---- FPS, updated once per second ----
	countedFrames++;
	elapsedT += deltaT;
	if(elapsedT > 1.0f) {
		float Fps = (float)countedFrames / elapsedT;
		std::ostringstream oss;
		oss << "FPS: " << Fps << "\n";
		txt.print(1.0f, -1.0f, oss.str(), TXT_FPS, "CO", false, false, true, TAL_RIGHT, TRH_RIGHT, TRV_TOP,
				  {1.0f,0.0f,0.0f,1.0f}, {0.8f,0.8f,0.0f,1.0f});
		elapsedT = 0.0f;
		countedFrames = 0;
	}

	// player's coordinates
	{
		std::ostringstream oss;
		oss << "Coords: (" << playerCoords[0] << ", " << playerCoords[1] << ", " << playerCoords[2] << ")\n";
		txt.print(1.0f, 1.0f, oss.str(), TXT_FPS, "CO", false, false, true, TAL_RIGHT, TRH_RIGHT, TRV_BOTTOM,
				  {1.0f,0.0f,0.0f,1.0f}, {0.8f,0.8f,0.0f,1.0f});
	}

	// ---- Current projection mode ----
	// (print() is cheap when the text does not change: the text mesh is rebuilt only on changes)
	txt.print(-0.98f, -0.99f, "View: " + viewMode, TXT_VIEW_MODE, "SS",
			  false, false, true, TAL_LEFT, TRH_LEFT, TRV_TOP,
			  {1,1,1,1}, {0,0,0,1}, {0.5f, 0.5f, 0.5f, 0.2f}, 1,1);

	// ---- Prompt to talk with an idle character nearby ----
	if(nearCharacterName != nullptr) {
		txt.print(0.5f, -0.2f, "Press E to talk\nwith " + *nearCharacterName, TXT_TALK_PROMPT, "CO",
				  false, true, true, TAL_CENTER, TRH_CENTER, TRV_MIDDLE,
				  {1,1,1,1}, {0.5,0,0,1}, {0.5,0,0,0.5}, 1.2, 1.2);
	} else {
		txt.removeText(TXT_TALK_PROMPT);
	}

	// ---- Prompt to use an interaction point nearby ----
	if(interactionLabel != nullptr) {
		txt.print(0.96f, -0.97f, "Press Z to interact\nwith " + *interactionLabel, TXT_INTERACT_PROMPT, "SS",
				  false, false, true, TAL_RIGHT, TRH_RIGHT, TRV_TOP,
				  {1,1,1,1}, {0.5,0,0,1}, {0.5,0,0,0.5}, 1.2, 1.2);
	} else {
		txt.removeText(TXT_INTERACT_PROMPT);
	}
}

void Hud::showDialogue(const std::string &text) {
	txt.print(0.0f, 0.96f, text, TXT_DIALOGUE, "CO",
			  false, true, true, TAL_CENTER, TRH_CENTER, TRV_BOTTOM,
			  {1,1,1,1}, {0,0,0,1.0}, {0,0,0,1}, 1.8, 1.8);
}

void Hud::hideDialogue() {
	txt.removeText(TXT_DIALOGUE);
}

void Hud::draw(VkCommandBuffer commandBuffer, int frameIndex) {
	txt.draw(commandBuffer, frameIndex);
}
