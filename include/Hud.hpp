#pragma once

#include <string>
#include "modules/Starter.hpp"
#include "modules/TextMaker.hpp"

/**
 * Head-up display: the game's text on screen (view mode, interaction prompts, dialogues).
 * (The debug information, e.g. FPS and coordinates, is in the Dear ImGui debug panel: ui/DebugPanel.hpp)
 * It wraps the TextMaker, whose text is drawn inside the final render pass (display space, after the HDR conversion).
 *
 * Usage:
 *  init()                               in localInit (the final render pass must already be initialized)
 *  pipelinesAndDescriptorSetsInit()     after the final render pass has been created
 *  update()                             every frame, with the current game state
 *  draw()                               every frame, inside the final render pass, after the scene image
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
	 * @param viewMode            name of the current view mode
	 * @param nearCharacterName   name of the idle character the player can talk to (nullptr if none)
	 * @param interactionLabel    label of the interaction point the player can use (nullptr if none)
	 */
	void update(const std::string &viewMode,
				const std::string *nearCharacterName, const std::string *interactionLabel);
	/** Shows / hides the dialogue line of a character */
	void showDialogue(const std::string &text);
	void hideDialogue();

	void draw(VkCommandBuffer commandBuffer, int frameIndex);
	/** Hidden, nothing is drawn (clean screenshots); update() keeps working */
	void setVisible(bool v) { visible = v; }
	bool isVisible() const { return visible; }

private:
	// Identifiers of the text blocks: printing with an id replaces the text that had it
	enum TextId {TXT_TALK_PROMPT = 1, TXT_DIALOGUE, TXT_INTERACT_PROMPT, TXT_VIEW_MODE};

	TextMaker txt;
	bool visible = true;
};
