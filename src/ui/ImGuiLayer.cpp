#include "ui/ImGuiLayer.hpp"

#include <cmath>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_vulkan.h>

namespace {
const char *FONT_FILE = "assets/fonts/LiberationSans-Regular.ttf";
const float FONT_SIZE = 17.0f;

void checkVk(VkResult r) {
	if(r != VK_SUCCESS) std::cerr << "Dear ImGui Vulkan backend: VkResult " << r << "\n";
}

float srgbToLinear(float c) {
	return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}
}

void ImGuiLayer::init(BaseProject *bp) {
	BP = bp;
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGuiIO &io = ImGui::GetIO();
	io.IniFilename = nullptr;	// no imgui.ini: every run starts with the same layout (reproducible captures)
	io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;	// always the arrow: no cursor changes sent to X
	resize((int)BP->windowWidth, (int)BP->windowHeight);

	ImGui::StyleColorsDark();
	ImGuiStyle &style = ImGui::GetStyle();
	style.WindowRounding = 4.0f;
	style.FrameRounding = 3.0f;
	style.GrabRounding = 3.0f;
	style.Colors[ImGuiCol_WindowBg].w = 0.88f;
	for(ImVec4 &c : style.Colors) {
		c.x = srgbToLinear(c.x);
		c.y = srgbToLinear(c.y);
		c.z = srgbToLinear(c.z);
	}

	if(!io.Fonts->AddFontFromFileTTF(FONT_FILE, FONT_SIZE)) {
		std::cerr << "Dear ImGui: font " << FONT_FILE << " not found, using the default one\n";
		io.Fonts->AddFontDefault();
	}

	// true: ImGui installs its GLFW callbacks and chains the ones BaseProject installed before (cursor, resize).
	// Only the callbacks are used: see the PERFORMANCE note in the header about ImGui_ImplGlfw_NewFrame
	ImGui_ImplGlfw_InitForVulkan(BP->window, true);
}

void ImGuiLayer::resize(int w, int h) {
	width = (float)w;
	height = (float)h;
}

void ImGuiLayer::createPipelines(RenderPass *targetRP) {
	ImGui_ImplVulkan_PipelineInfo pipelineInfo{};
	pipelineInfo.RenderPass = targetRP->renderPass;
	pipelineInfo.Subpass = 0;
	pipelineInfo.MSAASamples = targetRP->attachments[targetRP->firstColorAttIdx].properties->samples;	// (the final pass: single sample)

	if(backendReady) {
		// Swap-chain re-creation: same backend, new render pass
		ImGui_ImplVulkan_CreateMainPipeline(&pipelineInfo);
		return;
	}

	ImGui_ImplVulkan_InitInfo info{};
	info.ApiVersion = VK_API_VERSION_1_0;		// as the instance (BaseProject::createInstance)
	info.Instance = BP->instance;
	info.PhysicalDevice = BP->physicalDevice;
	info.Device = BP->device;
	info.QueueFamily = BP->findQueueFamilies(BP->physicalDevice).graphicsFamily.value();
	info.Queue = BP->graphicsQueue;
	info.DescriptorPoolSize = IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE;	// ImGui's own pool
	info.MinImageCount = 2;
	info.ImageCount = (uint32_t)BP->swapChainImages.size();
	info.PipelineInfoMain = pipelineInfo;
	info.CheckVkResultFn = checkVk;
	ImGui_ImplVulkan_Init(&info);
	backendReady = true;
}

void ImGuiLayer::beginFrame() {
	ImGui_ImplVulkan_NewFrame();
	// What ImGui_ImplGlfw_NewFrame would set, without asking the X server (the window is not scaled
	// on X11 and Windows: window size = framebuffer size). glfwGetTime() is a local clock read.
	ImGuiIO &io = ImGui::GetIO();
	io.DisplaySize = ImVec2(width, height);
	io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
	const double now = glfwGetTime();
	io.DeltaTime = lastTime > 0.0 && now > lastTime ? (float)(now - lastTime) : 1.0f / 60.0f;
	lastTime = now;
	ImGui::NewFrame();
	// Decided from the previous frame's windows: the game ignores what ImGui is using
	BP->uiWantsMouse = wantsMouse();
	BP->uiWantsKeyboard = wantsKeyboard();
}

void ImGuiLayer::endFrame() {
	ImGui::Render();
}

void ImGuiLayer::draw(VkCommandBuffer commandBuffer) {
	ImDrawData *data = ImGui::GetDrawData();
	if(data) ImGui_ImplVulkan_RenderDrawData(data, commandBuffer);
}

void ImGuiLayer::cleanup() {
	if(backendReady) ImGui_ImplVulkan_Shutdown();
	backendReady = false;
	ImGui_ImplGlfw_Shutdown();
	ImGui::DestroyContext();
}

bool ImGuiLayer::wantsMouse() const {
	return ImGui::GetIO().WantCaptureMouse;
}

bool ImGuiLayer::wantsKeyboard() const {
	return ImGui::GetIO().WantCaptureKeyboard;
}
