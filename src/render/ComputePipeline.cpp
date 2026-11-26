#include "render/ComputePipeline.hpp"

void ComputePipeline::init(VkDevice device, const std::string &spirvFile, VkDescriptorSetLayout setLayout, uint32_t pushConstantSize) {
	const std::vector<char> code = readFile(spirvFile);
	VkShaderModuleCreateInfo moduleInfo{
		.sType    = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
		.codeSize = code.size(),
		.pCode    = reinterpret_cast<const uint32_t *>(code.data())
	};
	VkShaderModule module;
	VK_CHECK(vkCreateShaderModule(device, &moduleInfo, nullptr, &module), "failed to create a compute shader module!");

	VkPushConstantRange range{.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT, .offset = 0, .size = pushConstantSize};
	VkPipelineLayoutCreateInfo layoutInfo{
		.sType                  = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
		.setLayoutCount         = 1,
		.pSetLayouts            = &setLayout,
		.pushConstantRangeCount = pushConstantSize > 0 ? 1u : 0u,
		.pPushConstantRanges    = pushConstantSize > 0 ? &range : nullptr
	};
	VK_CHECK(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &layout), "failed to create a compute pipeline layout!");

	VkComputePipelineCreateInfo info{
		.sType  = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
		.stage  = {
			.sType  = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
			.stage  = VK_SHADER_STAGE_COMPUTE_BIT,
			.module = module,
			.pName  = "main"
		},
		.layout = layout
	};
	VK_CHECK(vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline), "failed to create a compute pipeline!");
	vkDestroyShaderModule(device, module, nullptr);		// (the pipeline keeps what it needs)
}

void ComputePipeline::destroy(VkDevice device) {
	if(pipeline != VK_NULL_HANDLE) vkDestroyPipeline(device, pipeline, nullptr);
	if(layout != VK_NULL_HANDLE) vkDestroyPipelineLayout(device, layout, nullptr);
	pipeline = VK_NULL_HANDLE;
	layout = VK_NULL_HANDLE;
}
