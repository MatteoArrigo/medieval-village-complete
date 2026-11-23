#include "Hud.hpp"
#include <sstream>
#include <iomanip>

/* ---- Look and placement of every text on screen ----
 * Sizes are em sizes in pixels; offsets are in pixels from the anchor (x right, y down), so the margins
 * do not change with the window size. Fonts: Liberation Mono / Sans (assets/fonts, SIL Open Font License). */
namespace {
const std::string FONT_MONO      = "assets/fonts/LiberationMono-Regular.ttf";
const std::string FONT_MONO_BOLD = "assets/fonts/LiberationMono-Bold.ttf";
const std::string FONT_SANS      = "assets/fonts/LiberationSans-Regular.ttf";

const glm::vec4 WHITE = {1.0f, 1.0f, 1.0f, 1.0f};
const glm::vec4 BLACK = {0.0f, 0.0f, 0.0f, 1.0f};
const glm::vec4 DARK_RED = {0.5f, 0.0f, 0.0f, 1.0f};

// Debug information in the corners: red with a yellow outline
const TextStyle STYLE_DEBUG = {FONT_MONO, 28.0f, TextAlign::RIGHT, {1.0f, 0.0f, 0.0f, 1.0f}, {0.8f, 0.8f, 0.0f, 1.0f}};
const TextStyle STYLE_VIEW_MODE = {FONT_SANS, 28.0f, TextAlign::LEFT, WHITE, BLACK, {0.5f, 0.5f, 0.5f, 0.2f}};
const TextStyle STYLE_TALK_PROMPT = {FONT_MONO_BOLD, 34.0f, TextAlign::CENTER, WHITE, DARK_RED, {0.5f, 0.0f, 0.0f, 0.5f}};
const TextStyle STYLE_INTERACT_PROMPT = {FONT_SANS, 34.0f, TextAlign::RIGHT, WHITE, DARK_RED, {0.5f, 0.0f, 0.0f, 0.5f}};
const TextStyle STYLE_DIALOGUE = {FONT_MONO_BOLD, 50.0f, TextAlign::CENTER, WHITE, BLACK, BLACK};
}

void Hud::init(BaseProject *bp, int width, int height, RenderPass *mainRP) {
	// Every font used by the styles above: their glyphs are rendered into the text atlas once, here
	txt.init(bp, width, height, mainRP, {FONT_MONO, FONT_MONO_BOLD, FONT_SANS});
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
		std::ostringstream oss;
		oss << "FPS: " << std::fixed << std::setprecision(0) << (float)countedFrames / elapsedT;
		txt.print(TXT_FPS, oss.str(), STYLE_DEBUG, TextAnchor::TOP_RIGHT, {-8.0f, 4.0f});
		elapsedT = 0.0f;
		countedFrames = 0;
	}

	// ---- Player's coordinates ----
	{
		std::ostringstream oss;
		oss << std::fixed << std::setprecision(2)
			<< "Coords: (" << playerCoords.x << ", " << playerCoords.y << ", " << playerCoords.z << ")";
		txt.print(TXT_COORDS, oss.str(), STYLE_DEBUG, TextAnchor::BOTTOM_RIGHT, {-8.0f, -4.0f});
	}

	// ---- Current projection mode ----
	// (print() is cheap when the text does not change: the text mesh is rebuilt only on changes)
	txt.print(TXT_VIEW_MODE, "View: " + viewMode, STYLE_VIEW_MODE, TextAnchor::TOP_LEFT, {15.0f, 4.0f});

	// ---- Prompt to talk with an idle character nearby: to the right of the player ----
	if(nearCharacterName != nullptr) {
		txt.print(TXT_TALK_PROMPT, "Press E to talk\nwith " + *nearCharacterName, STYLE_TALK_PROMPT,
				  TextAnchor::CENTER, {375.0f, -100.0f});
	} else {
		txt.removeText(TXT_TALK_PROMPT);
	}

	// ---- Prompt to use an interaction point nearby ----
	if(interactionLabel != nullptr) {
		txt.print(TXT_INTERACT_PROMPT, "Press Z to interact\nwith " + *interactionLabel, STYLE_INTERACT_PROMPT,
				  TextAnchor::TOP_RIGHT, {-30.0f, 45.0f});
	} else {
		txt.removeText(TXT_INTERACT_PROMPT);
	}
}

void Hud::showDialogue(const std::string &text) {
	txt.print(TXT_DIALOGUE, text, STYLE_DIALOGUE, TextAnchor::BOTTOM, {0.0f, -20.0f});
}

void Hud::hideDialogue() {
	txt.removeText(TXT_DIALOGUE);
}

void Hud::draw(VkCommandBuffer commandBuffer, int frameIndex) {
	txt.draw(commandBuffer, frameIndex);
}
