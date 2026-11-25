#pragma once

#include "modules/Starter.hpp"

/**
 * Dear ImGui (external/imgui) set up on the application's window and final render pass (post.finalPass(), single sample): the GLFW backend
 * for the input, the Vulkan backend for the drawing. It only owns ImGui's lifetime; what the windows
 * show is up to the caller (see DebugPanel).
 *
 * Usage, following the life cycle of BaseProject:
 *  init()                     in localInit (after the window exists): context, style, font, input callbacks
 *  createPipelines(finalRP)   in pipelinesAndDescriptorSetsInit, after the final render pass is created.
 *                             The first time it initializes the Vulkan backend; after a swap-chain
 *                             re-creation it only re-creates ImGui's pipeline for the new render pass
 *  beginFrame()               at the start of updateUniformBuffer, before the game reads the input:
 *                             it also tells the BaseProject whether ImGui is using the mouse / keyboard
 *  ImGui::...                 the windows of the frame
 *  endFrame()                 at the end of updateUniformBuffer: builds the draw data
 *  draw(commandBuffer)        inside the final render pass, after everything else
 *  cleanup()                  in localCleanup
 *
 * PERFORMANCE: the GLFW backend is used only for its event callbacks (mouse, keys, focus: they feed ImGui
 * directly), not for its per-frame ImGui_ImplGlfw_NewFrame(). That function asks GLFW for the window size,
 * the framebuffer size and the focus at every frame: on X11 each is a synchronous round-trip to the X
 * server, which on WSLg cost ~7 ms per frame (the game update went from 0.7 to 7-9 ms with the panel
 * hidden). beginFrame() sets the same inputs from what is already known: the size (resize()), the time.
 *
 * The swap chain is sRGB: the GPU converts what the shaders write from linear to sRGB. ImGui's colors are
 * meant as sRGB values, so the style colors are converted to linear once in init(), otherwise every panel
 * would look washed out.
 */
class ImGuiLayer {
public:
	void init(BaseProject *bp);
	void createPipelines(RenderPass *targetRP);
	/** The window's new size in pixels (from BaseProject::onWindowResize) */
	void resize(int width, int height);
	void beginFrame();
	void endFrame();
	void draw(VkCommandBuffer commandBuffer);
	void cleanup();

	/** ImGui is using the mouse (pointer over a window, or dragging a widget) / the keyboard (text field) */
	bool wantsMouse() const;
	bool wantsKeyboard() const;

private:
	BaseProject *BP = nullptr;
	bool backendReady = false;
	float width = 0.0f, height = 0.0f;
	double lastTime = 0.0;
};
