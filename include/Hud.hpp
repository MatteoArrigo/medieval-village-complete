#pragma once

#include <string>
#include "modules/Starter.hpp"
#include "modules/TextMaker.hpp"

/**
 * Head-up display: all the text drawn on screen (FPS counter, view mode, interaction prompts, dialogues).
 * It wraps the TextMaker, whose text is drawn inside the main render pass.
 *
 * Usage:
 *  init()                               in localInit (the main render pass must already be initialized)
 *  pipelinesAndDescriptorSetsInit()     after the main render pass has been created
 *  update()                             every frame, with the current game state
 *  draw()                               every frame, inside the main render pass, after the scene
 */
class Hud {
public:
	void init(BaseProject *bp, int width, int height, RenderPass *mainRP);
	void pipelinesAndDescriptorSetsInit();
	void pipelinesAndDescriptorSetsCleanup();
	void localCleanup();
	void resize(int width, int height);

	/**
	 * Updates the per-frame text.
	 * @param deltaT              duration of the last frame (for the FPS counter)
	 * @param viewMode            name of the current view mode
	 * @param nearCharacterName   name of the idle character the player can talk to (nullptr if none)
	 * @param interactionLabel    label of the interaction point the player can use (nullptr if none)
	 * @param playerCoords        position of the player, shown in a corner
	 */
	void update(float deltaT, const std::string &viewMode,
				const std::string *nearCharacterName, const std::string *interactionLabel,
				glm::vec3 playerCoords);
	/** Shows / hides the dialogue line of a character */
	void showDialogue(const std::string &text);
	void hideDialogue();

	void draw(VkCommandBuffer commandBuffer, int frameIndex);

private:
	// Identifiers of the text blocks: printing with an id replaces the text that had it
	enum TextId {TXT_FPS = 1, TXT_TALK_PROMPT, TXT_DIALOGUE, TXT_INTERACT_PROMPT, TXT_VIEW_MODE, TXT_COORDS};

	TextMaker txt;
	float elapsedT = 0.0f;
	int countedFrames = 0;
};
