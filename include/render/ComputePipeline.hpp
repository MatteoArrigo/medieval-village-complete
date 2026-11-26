#pragma once

#include "modules/Starter.hpp"

/**
 * A compute pipeline: one compute shader (SPIR-V file), one descriptor set layout (set 0) and optional push
 * constants. It does not depend on the swap chain: create it once (init) and destroy it at exit.
 *
 * Usage: bind(), push(), vkCmdBindDescriptorSets(... layout ...), dispatch(); the synchronization with the
 * passes before and after it is the caller's (pipeline barriers).
 */
struct ComputePipeline {
	VkPipeline pipeline = VK_NULL_HANDLE;
	VkPipelineLayout layout = VK_NULL_HANDLE;

	void init(VkDevice device, const std::string &spirvFile, VkDescriptorSetLayout setLayout, uint32_t pushConstantSize);
	void destroy(VkDevice device);

	void bind(VkCommandBuffer cb) const { vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline); }
	void bindSet(VkCommandBuffer cb, VkDescriptorSet set) const {
		vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, nullptr);
	}
	template<typename T> void push(VkCommandBuffer cb, const T &constants) const {
		vkCmdPushConstants(cb, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(T), &constants);
	}
	/** Enough workgroups of groupSize x groupSize threads to cover width x height */
	static void dispatch(VkCommandBuffer cb, uint32_t width, uint32_t height, uint32_t groupSize) {
		vkCmdDispatch(cb, (width + groupSize - 1) / groupSize, (height + groupSize - 1) / groupSize, 1);
	}
};
